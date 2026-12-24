#include "games/nfs/rivals/hooks/tick_camera.hpp"

#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <array>
#include <chrono>
#include <optional>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <utility>

#include "core/logger.hpp"

#include "core/diagnostics/callback_lock.hpp"
#include "core/diagnostics/seh_guard.hpp"
#include "core/mem/address.hpp"
#include "core/mem/hook.hpp"
#include "core/mem/insn.hpp"
#include "core/mem/lifetime.hpp"
#include "core/mem/write.hpp"

#include "games/nfs/rivals/hooks/pause.hpp"
#include "games/nfs/rivals/hooks/vehicle_interpolation.hpp"
#include "games/nfs/rivals/registry.hpp"
#include "games/nfs/rivals/structs.hpp"
#include "games/nfs/rivals/transform_interp.hpp"

namespace games::nfs::rivals {
    namespace {
        using diagnostics::CallbackScope;
        using diagnostics::release_after_fault;

        using PostFrame = fb::CinebotCameraVtable::PostFrameUpdateFn;

        // Cameras are few; the map is dropped if it ever grows past this, since a dropped entry
        // only costs the camera one tick of showing its shot unblended.
        constexpr std::size_t k_max_tracked_cameras = 64;

        // Everything below runs on the main thread: the views' post-sim update at the end of
        // each client tick, and their post-frame update once per frame.
        PostFrame g_post_frame = nullptr;
        /// The Cinebot lookup from a mode handle to its mode entity, or null.
        using FindMode = const fb::CinebotCameraModeEntity *(*)(const fb::CinebotModeHandle *);
        FindMode       g_find_mode = nullptr;
        std::uintptr_t g_return    = 0;      ///< A `ret` a skipped evaluation returns through.
        std::uint64_t  g_tick      = 0;      ///< Camera evaluations so far.
        std::uint64_t  g_sim_tick  = 0;      ///< Sim ticks so far, not counting frozen ones.
        CameraCadence  g_cadence;            ///< Which sim ticks the cameras are evaluated on.
        CameraHold     g_hold;               ///< Which frames hold the cameras still.
        bool           g_step       = false; ///< The cameras are evaluated on the current tick.
        bool           g_evaluating = false;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        mem::MidHook g_post_frame_hook;
        mem::MidHook g_tick_hook;
        mem::MidHook g_destroy_hook;
        mem::MidHook g_step_hook;
#pragma clang diagnostic pop

        /// What the plugin knows about one Cinebot camera.
        struct TrackedCamera {
            CameraHistory               history;
            std::optional<CameraShot>   shown;          ///< Shot shown on the latest frame.
            bool                        was_active {};  ///< Active flag at the previous tick.
            const fb::CinebotModeState *mode {};        ///< Newest mode state at the previous tick,
            std::uint64_t               mode_target {}; ///< the mode it moves to,
            bool                        mode_cut {};    ///< and whether it had jumped by then.
        };

        auto cameras() -> std::unordered_map<const fb::CinebotCamera *, TrackedCamera> & {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
            static std::unordered_map<const fb::CinebotCamera *, TrackedCamera> map;
#pragma clang diagnostic pop
            return map;
        }

        auto active() -> bool {
            auto &reg = registry();
            return reg.enabled<TickCameraHook>() && reg.enabled<SettingsOverrideHook>() &&
                   reg.config<SettingsOverrideHook>().unlock.get();
        }

        auto tracing() -> bool {
            auto &reg = registry();
            return reg.enabled<TraceHook>() && reg.config<TraceHook>().trace.get();
        }

        // The camera's newest mode state, or null.
        auto newest_mode(const fb::CinebotCamera &camera) -> const fb::CinebotModeState * {
            const fb::CinebotModeNode *const tail = camera.Modes.Tail;
            return tail == nullptr || tail == &camera.Modes ? nullptr : tail->State;
        }

        // Whether the mode the camera's newest mode state leads to is an insert shot.
        auto insert_shot(const fb::CinebotCamera &camera) -> bool {
            const fb::CinebotModeState *const state = newest_mode(camera);
            if (g_find_mode == nullptr || state == nullptr) {
                return false;
            }
            const fb::CinebotCameraModeEntity *const     mode = g_find_mode(&state->Target);
            const fb::CinebotCameraModeEntityData *const data = mode != nullptr ? mode->Data
                                                                                : nullptr;
            // IsInsertShot is set on modes that cut away from the car to a shot of their own.
            return data != nullptr && data->IsInsertShot;
        }

        /// The newest Cinebot mode state of a camera after a tick's evaluation, for the trace.
        struct ModeTrace {
            const fb::CinebotModeState *state {};
            std::uint64_t               target {};
            std::uint32_t               states {};
            float                       progress {};
            float                       elapsed {};
            std::uint32_t               status {};
            bool                        jumped {};
            bool                        blending {};
            float                       delay {-1.0F};
            float                       time {-1.0F};
            std::uint32_t               type {};
            bool                        insert {};
            bool                        anchored {};
        };

        auto read_mode_trace(const fb::CinebotCamera &camera) -> ModeTrace {
            ModeTrace                        b {};
            const fb::CinebotModeNode *const tail = camera.Modes.Tail;
            b.states                              = camera.ModesSize;
            b.blending                            = camera.Blending != 0;
            b.insert                              = insert_shot(camera);
            if (tail == nullptr || tail == &camera.Modes) {
                return b;
            }
            b.state                                           = tail->State;
            b.target                                          = b.state->Target.Key;
            b.progress                                        = b.state->Progress;
            b.elapsed                                         = b.state->Elapsed;
            b.status                                          = b.state->Status;
            b.jumped                                          = b.state->Jumped != 0;
            const fb::CinebotTransitionData *const transition = b.state->Transition;
            if (transition != nullptr) {
                b.delay = transition->TimeToDelay;
                b.time  = transition->Time;
                // Traced as the number the enum holds.
                b.type = static_cast<std::uint32_t>(std::to_underlying(transition->Blend));
            }
            return b;
        }

        /// What happened to a camera: evaluated on a tick (`T`), shown between ticks on a frame
        /// (`F`), or left to evaluate itself on a frame for want of a shot from this tick (`R`).
        struct CameraEvent {
            double                   ms {};
            const fb::CinebotCamera *camera {};
            std::uint64_t            tick {};
            char                     kind {};
            CutHint                  hint {};
            bool                     snapped {};
            float                    factor {};
            std::array<float, 3>     pos {};
            std::array<float, 3>     fwd {};
            ModeTrace                blend {}; ///< On ticks only.
        };

        constexpr std::size_t                    k_camera_events = 2000;
        std::array<CameraEvent, k_camera_events> g_events {};
        std::size_t                              g_event_next  = 0;
        std::size_t                              g_event_count = 0;
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wglobal-constructors"
        const auto g_event_epoch = std::chrono::steady_clock::now();
#pragma clang diagnostic pop

        void record_event(char                     kind,
                          const fb::CinebotCamera &camera,
                          CutHint                  hint,
                          bool                     snapped,
                          float                    factor,
                          bool                     anchored = false) {
            if (!tracing()) {
                return;
            }
            const LinearTransform t   = camera.Transform;
            g_events.at(g_event_next) = CameraEvent {
                .ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() -
                                                                g_event_epoch)
                          .count(),
                .camera  = &camera,
                .tick    = g_tick,
                .kind    = kind,
                .hint    = hint,
                .snapped = snapped,
                .factor  = factor,
                .pos     = {t.trans.at(0), t.trans.at(1), t.trans.at(2)},
                .fwd     = {t.forward.at(0), t.forward.at(1), t.forward.at(2)},
                .blend   = kind == 'T' ? read_mode_trace(camera) : ModeTrace {},
            };
            g_events.at(g_event_next).blend.anchored = anchored;
            g_event_next                             = (g_event_next + 1) % k_camera_events;
            g_event_count                            = std::min(g_event_count + 1, k_camera_events);
        }

        void write_shot(fb::CinebotCamera &camera, const CameraShot &shot) {
            camera.Transform = shot.transform;
            camera.Fov       = shot.fov;
        }

        // What the game says about the shot the camera just evaluated: a certain cut when the
        // camera was just activated, a possible cut when the newest of its mode states finished its
        // transition without blending (a view switch, which changes the mode of the same camera,
        // but also mode changes that leave the camera where it was). Updates what `state`
        // remembers.
        auto evaluated_cut(const fb::CinebotCamera &camera, TrackedCamera &state) -> CutHint {
            const bool is_active = camera.Active != 0;
            const bool activated = is_active && !state.was_active;
            state.was_active     = is_active;
            const CutHint base   = activated ? CutHint::certain : CutHint::none;

            const fb::CinebotModeNode *const tail = camera.Modes.Tail;
            if (tail == nullptr || tail == &camera.Modes) {
                return base;
            }
            const fb::CinebotModeState *const mode   = tail->State;
            const std::uint64_t               target = mode->Target.Key;
            const bool                        jumped = mode->Jumped != 0;
            const bool seen   = mode == state.mode && target == state.mode_target && state.mode_cut;
            state.mode        = mode;
            state.mode_target = target;
            state.mode_cut    = jumped;
            if (base == CutHint::none && jumped && !seen) {
                return CutHint::possible;
            }
            return base;
        }

        // Camera views' post-sim update entry, once at the end of every client tick, before the
        // cameras' own: decides whether they are evaluated on this tick.
        struct ViewsPostSim {
            [[maybe_unused]] static constexpr std::string_view name = "TickCamera";

            [[maybe_unused]] static void operator()(mem::Registers & /*regs*/) {
                if (world_frozen()) {
                    return;
                }
                ++g_sim_tick;
                g_step = g_cadence.on_tick(sim_tick_length());
                if (g_step) {
                    ++g_tick;
                }
            }
        };

        // CinebotCamera destructor body, camera in rcx.
        struct ForgetCamera {
            [[maybe_unused]] static constexpr std::string_view name = "TickCamera";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                cameras().erase(mem::start_lifetime_as<const fb::CinebotCamera>(regs.rcx));
            }
        };

        // In `CinebotCamera::postFrameUpdate`, where both paths of its clamp of the time step to
        // 0.033 s meet: on the tick's own evaluation, gives Cinebot the span since the previous
        // evaluation when that is longer than a camera step. Frame-driven evaluations keep the
        // game's clamp.
        struct StepClamped {
            [[maybe_unused]] static constexpr std::string_view name = "TickCamera";

            // The step and the clamped step, relative to rsp at the hook site: IDA's
            // `[rsp+28h+arg_8]` and `[rsp+28h+arg_C]` (encoded as `[rsp+38h]` and `[rsp+3Ch]`):
            // the two halves of rdx's home slot, 0x10 above rsp at entry, past the 0x28 bytes of
            // the function's `push rdi` and `sub rsp, 20h`, after which rsp stays put up to the
            // hook.
            static constexpr std::size_t k_step_slot         = 0x38;
            static constexpr std::size_t k_clamped_step_slot = 0x3C;

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (!g_evaluating) {
                    return;
                }
                const auto dt      = mem::read<float>(regs.rsp + k_step_slot);
                auto      &clamped = mem::span_at<float>(regs.rsp + k_clamped_step_slot, 1).front();
                clamped            = cinebot_step_dt(dt, clamped);
            }
        };

        // The body of the post-sim update, under the SEH guard as a mid hook callback would be. Its
        // scope is for the vehicle interpolation lock the anchoring takes.
        struct PostSimBody {
            [[maybe_unused]] static constexpr std::string_view name = "TickCamera";

            static void on_fault() {
                g_evaluating = false;
                release_after_fault();
            }

            [[maybe_unused]] static void operator()(fb::CinebotCamera *const          camera,
                                                    const fb::CameraUpdateInfo *const info) {
                const CallbackScope scope;
                if (!active() || world_frozen() || !g_step) {
                    return;
                }
                alignas(16) fb::CameraUpdateInfo stepped = *info;
                stepped.Dt                               = g_cadence.span();
                g_evaluating                             = true;
                g_post_frame(camera, &stepped);
                g_evaluating = false;
                if (cameras().size() > k_max_tracked_cameras) {
                    cameras().clear();
                }
                auto                 &state     = cameras()[camera];
                const CutHint         hint      = evaluated_cut(*camera, state);
                const LinearTransform transform = camera->Transform;
                const float           fov       = camera->Fov;
                state.history.on_tick(g_tick, g_sim_tick, transform, fov, hint);
                bool anchored = false;
                if (state.history.snapped() && !insert_shot(*camera)) {
                    if (const auto step = player_vehicle_step()) {
                        anchored = state.history.anchor(step->latest, step->before);
                    }
                }
                record_event('T', *camera, hint, state.history.snapped(), 0.0F, anchored);
                if (state.history.snapped()) {
                    state.shown.reset();
                } else if (state.shown) {
                    write_shot(*camera, *state.shown);
                }
            }
        };

        // Replaces the Cinebot camera's empty post-sim update: evaluates the shot as the game
        // would every frame and records it, then, unless the camera cut, puts back the shot shown
        // on screen, so that until the next frame's blend everything that reads the camera (the
        // HUD's sway among them, before the cameras' post-frame update) sees what is shown rather
        // than a shot ahead of it.
        // On a tick that is not a camera step it does nothing; on a step the camera is evaluated
        // with the sim time since the last step, as at 30 Hz, whatever the simulation's rate.
        // A fault in the body leaves the empty update the slot held. No dead flag is needed: the
        // body never runs again, and on_fault has cleared g_evaluating; the camera history it fed
        // goes stale, and stale history yields no shot.
        void post_sim(fb::CinebotCamera *const camera, fb::CameraUpdateInfo *const info) {
            std::ignore = diagnostics::guarded_call<PostSimBody>(camera, info);
        }

        // The shot to show on a frame `factor` of the way through the latest tick, or at its end
        // when `held`: the camera at the playback delay behind it, or, while vehicles are not
        // drawn between ticks, the newest shot, which matches the car as drawn. `std::nullopt`
        // unless the camera was evaluated on the latest step.
        auto shown_shot(const CameraHistory &history, float factor, bool held)
            -> std::optional<CameraShot> {
            auto shot = history.frame(g_tick,
                                      frame_ticks(g_sim_tick, factor, held),
                                      CameraCadence::delay_ticks(sim_tick_length()));
            if (shot && !vehicles_interpolated()) {
                shot = history.newest();
            }
            return shot;
        }

        // Cinebot camera's post-frame update entry, camera in rcx and info in rdx: unless this is
        // the tick's own evaluation, show the camera between its shots and return without
        // evaluating. While the pause has frozen the world, hold the camera at the end of the
        // latest tick instead, since evaluating against frozen cars keeps shaking the camera, and
        // keep it there until the next tick.
        struct PostFrameEntry {
            [[maybe_unused]] static constexpr std::string_view name = "TickCamera";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (g_evaluating || !registry().enabled<TickCameraHook>()) {
                    return;
                }
                const bool frozen = world_frozen();
                const bool held   = g_hold.on_frame(g_sim_tick, frozen);
                if (frozen) {
                    hold(regs);
                    return;
                }
                if (!active()) {
                    return;
                }
                auto      &camera = *mem::start_lifetime_as<fb::CinebotCamera>(regs.rcx);
                const auto it     = cameras().find(&camera);
                if (it == cameras().end()) {
                    return;
                }
                auto       &state = it->second;
                const float factor =
                    mem::start_lifetime_as<const fb::CameraUpdateInfo>(regs.rdx)->Factor;
                state.shown = shown_shot(state.history, factor, held);
                if (!state.shown) {
                    record_event('R', camera, CutHint::none, false, factor);
                    return;
                }
                write_shot(camera, *state.shown);
                record_event('F', camera, CutHint::none, false, factor);
                regs.rip = g_return;
            }

            // Returns without evaluating, showing the camera at the end of the latest tick, else
            // the shot last shown if there is one, else leaving the camera where the game last put
            // it.
            static void hold(mem::Registers &regs) {
                auto      &camera = *mem::start_lifetime_as<fb::CinebotCamera>(regs.rcx);
                const auto it     = cameras().find(&camera);
                if (active() && it != cameras().end()) {
                    auto &state = it->second;
                    if (auto shot = shown_shot(state.history, 1.0F, true)) {
                        state.shown = shot;
                    }
                    if (state.shown) {
                        write_shot(camera, *state.shown);
                    }
                }
                regs.rip = g_return;
            }
        };

        template<typename Functor>
        auto install_one(mem::MidHook &slot, std::uintptr_t addr) -> bool {
            auto result = mem::hook::make<Functor>(addr);
            if (!result) {
                logger::get()->error("NFSRivals TickCameraHook: 0x{:X}: {}", addr, result.error());
                return false;
            }
            slot = std::move(*result);
            return true;
        }
    } // namespace

    void dump_camera_events() {
        logger::get()->info("[Trace] camera dump: last {} events", g_event_count);
        for (std::size_t i = 0; i < g_event_count; ++i) {
            const auto &e =
                g_events.at((g_event_next + k_camera_events - g_event_count + i) % k_camera_events);
            logger::get()->info("[Trace] c {:.1f} {} cam={} tick={} hint={} snap={} k={:.3f} "
                                "pos=({:.2f},{:.2f},{:.2f}) fwd=({:.3f},{:.3f},{:.3f})",
                                e.ms,
                                e.kind,
                                static_cast<const void *>(e.camera),
                                e.tick,
                                std::to_underlying(e.hint),
                                e.snapped ? 1 : 0,
                                e.factor,
                                e.pos.at(0),
                                e.pos.at(1),
                                e.pos.at(2),
                                e.fwd.at(0),
                                e.fwd.at(1),
                                e.fwd.at(2));
            if (e.kind == 'T') {
                const auto &b = e.blend;
                logger::get()->info("[Trace]   mode state={} target={:#x} states={} status={} "
                                    "progress={:.3f} elapsed={:.3f} jumped={} blending={} "
                                    "delay={:.3f} time={:.3f} type={} insert={} anchored={}",
                                    static_cast<const void *>(b.state),
                                    b.target,
                                    b.states,
                                    b.status,
                                    b.progress,
                                    b.elapsed,
                                    b.jumped ? 1 : 0,
                                    b.blending ? 1 : 0,
                                    b.delay,
                                    b.time,
                                    b.type,
                                    b.insert ? 1 : 0,
                                    b.anchored ? 1 : 0);
            }
        }
        g_event_count = 0;
    }
} // namespace games::nfs::rivals

namespace hooks {
    auto HookTraits<games::nfs::rivals::TickCameraHook>::install(const Addrs &addrs) -> bool {
        namespace nr          = games::nfs::rivals;
        const auto vtable     = mem::insn::read_rel(addrs.cinebot_vtable_ref.value() + 3);
        const auto post_frame = addrs.cinebot_post_frame.value();
        const auto views_post_sim =
            mem::insn::read_rel(addrs.camera_views_post_sim_jump.value() + 1);

        // The post-sim slot must still hold the empty stub (`ret` or `ret 0`), which the skipped
        // evaluation then returns through, and the post-frame slot the function hooked below.
        const auto &slots  = *mem::start_lifetime_as<const nr::fb::CinebotCameraVtable>(vtable);
        const auto  stub   = mem::address_of(slots.PostSimUpdate);
        const auto  opcode = mem::read<std::uint8_t>(stub);
        if ((opcode != 0xC3 && opcode != 0xC2) ||
            mem::address_of(slots.PostFrameUpdate) != post_frame) {
            logger::get()->error("NFSRivals TickCameraHook: Cinebot camera vtable 0x{:X} is not as "
                                 "expected",
                                 vtable);
            return false;
        }
        nr::g_return     = stub;
        nr::g_post_frame = reinterpret_cast<nr::PostFrame>(post_frame);
        if (addrs.cinebot_find_mode) {
            nr::g_find_mode = reinterpret_cast<nr::FindMode>(*addrs.cinebot_find_mode);
        } else {
            logger::get()->warn("NFSRivals TickCameraHook: Cinebot mode lookup not found, insert "
                                "shots anchored to the car on cuts");
        }

        if (!nr::install_one<nr::ForgetCamera>(nr::g_destroy_hook,
                                               addrs.cinebot_destructor.value()) ||
            !nr::install_one<nr::ViewsPostSim>(nr::g_tick_hook, views_post_sim) ||
            !nr::install_one<nr::PostFrameEntry>(nr::g_post_frame_hook, post_frame)) {
            nr::g_tick_hook.reset();
            nr::g_destroy_hook.reset();
            return false;
        }
        const nr::fb::CinebotCameraVtable::PostSimUpdateFn post_sim = &nr::post_sim;
        if (!mem::write(vtable + offsetof(nr::fb::CinebotCameraVtable, PostSimUpdate), post_sim)) {
            logger::get()->error("NFSRivals TickCameraHook: could not patch the Cinebot camera "
                                 "vtable");
            nr::g_post_frame_hook.reset();
            nr::g_tick_hook.reset();
            nr::g_destroy_hook.reset();
            return false;
        }
        if (!addrs.cinebot_step_clamped ||
            !nr::install_one<nr::StepClamped>(nr::g_step_hook, *addrs.cinebot_step_clamped)) {
            logger::get()->warn("NFSRivals TickCameraHook: Cinebot time step clamp not hooked, the "
                                "camera may misread the car's speed at simulation rates 30 does "
                                "not divide");
        }
        logger::get()->info("NFSRivals TickCameraHook: installed (Cinebot vtable 0x{:X})", vtable);
        return true;
    }
} // namespace hooks
