#include "games/nfs/rivals/hooks/tick_camera.hpp"

#include <cstdint>

#include <algorithm>
#include <array>
#include <chrono>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <utility>

#include "core/logger.hpp"

#include "core/mem/hook.hpp"
#include "core/mem/insn.hpp"
#include "core/mem/write.hpp"

#include "games/nfs/rivals/hooks/pause.hpp"
#include "games/nfs/rivals/hooks/vehicle_interpolation.hpp"
#include "games/nfs/rivals/registry.hpp"
#include "games/nfs/rivals/transform_interp.hpp"

namespace games::nfs::rivals {
    namespace {
        /// `CinebotCamera::postFrameUpdate(camera, info)`.
        using PostFrame = void (*)(std::uintptr_t, const void *);

        // Cameras are few; the map is dropped if it ever grows past this, since a dropped entry
        // only costs the camera one tick of showing its shot unblended.
        constexpr std::size_t k_max_tracked_cameras = 64;

        // Everything below runs on the main thread: the views' post-sim update at the end of
        // each client tick, and their post-frame update once per frame.
        PostFrame g_post_frame = nullptr;
        /// The Cinebot lookup from a mode handle to its mode entity, or null.
        using FindMode              = std::uintptr_t (*)(std::uintptr_t);
        FindMode       g_find_mode  = nullptr;
        std::uintptr_t g_return     = 0; ///< A `ret` a skipped evaluation returns through.
        std::uint64_t  g_tick       = 0; ///< Post-sim updates of the views so far.
        bool           g_evaluating = false;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        mem::MidHook g_post_frame_hook;
        mem::MidHook g_tick_hook;
        mem::MidHook g_destroy_hook;
#pragma clang diagnostic pop

        /// What the plugin knows about one Cinebot camera.
        struct CameraState {
            CameraHistory             history;
            std::optional<CameraShot> shown;          ///< Shot shown on the latest frame.
            bool                      was_active {};  ///< Active flag at the previous tick.
            std::uintptr_t            mode {};        ///< Newest mode state at the previous tick,
            std::uintptr_t            mode_target {}; ///< the mode it moves to,
            bool                      mode_cut {};    ///< and whether it had jumped by then.
        };

        auto cameras() -> std::unordered_map<std::uintptr_t, CameraState> & {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
            static std::unordered_map<std::uintptr_t, CameraState> map;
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

        // The camera's newest mode state, or 0.
        auto newest_mode(std::uintptr_t camera) -> std::uintptr_t {
            const auto list = camera + k_cinebot_modes;
            const auto tail = mem::read<std::uintptr_t>(list + k_cinebot_modes_tail);
            return tail == 0 || tail == list
                       ? 0
                       : mem::read<std::uintptr_t>(tail + k_cinebot_mode_node_state);
        }

        // Whether the mode the camera's newest mode state leads to is an insert shot.
        auto insert_shot(std::uintptr_t camera) -> bool {
            const auto state = newest_mode(camera);
            if (g_find_mode == nullptr || state == 0) {
                return false;
            }
            const auto mode = g_find_mode(state + k_cinebot_mode_target_handle);
            const auto data =
                mode != 0 ? mem::read<std::uintptr_t>(mode + k_cinebot_mode_entity_data) : 0;
            return data != 0 && mem::read<std::uint8_t>(data + k_cinebot_mode_insert_shot) != 0;
        }

        /// The newest Cinebot mode state of a camera after a tick's evaluation, for the trace.
        struct Blend {
            std::uintptr_t state {};
            std::uintptr_t target {};
            std::uint32_t  states {};
            float          progress {};
            float          elapsed {};
            std::uint32_t  status {};
            bool           jumped {};
            bool           blending {};
            float          delay {-1.0F};
            float          time {-1.0F};
            std::uint32_t  type {};
            bool           insert {};
            bool           anchored {};
        };

        auto read_blend(std::uintptr_t camera) -> Blend {
            Blend      b {};
            const auto list = camera + k_cinebot_modes;
            const auto tail = mem::read<std::uintptr_t>(list + k_cinebot_modes_tail);
            b.states        = mem::read<std::uint32_t>(camera + k_cinebot_modes_size);
            b.blending      = mem::read<std::uint8_t>(camera + k_cinebot_blending) != 0;
            b.insert        = insert_shot(camera);
            if (tail == 0 || tail == list) {
                return b;
            }
            b.state               = mem::read<std::uintptr_t>(tail + k_cinebot_mode_node_state);
            b.target              = mem::read<std::uintptr_t>(b.state + k_cinebot_mode_target);
            b.progress            = mem::read<float>(b.state + k_cinebot_mode_progress);
            b.elapsed             = mem::read<float>(b.state + k_cinebot_mode_elapsed);
            b.status              = mem::read<std::uint32_t>(b.state + k_cinebot_mode_status);
            b.jumped              = mem::read<std::uint8_t>(b.state + k_cinebot_mode_jumped) != 0;
            const auto transition = mem::read<std::uintptr_t>(b.state + k_cinebot_mode_transition);
            if (transition != 0) {
                b.delay = mem::read<float>(transition + k_cinebot_transition_delay);
                b.time  = mem::read<float>(transition + k_cinebot_transition_time);
                b.type  = mem::read<std::uint32_t>(transition + k_cinebot_transition_blend);
            }
            return b;
        }

        /// What happened to a camera: evaluated on a tick (`T`), shown between ticks on a frame
        /// (`F`), or left to evaluate itself on a frame for want of a shot from this tick (`R`).
        struct CameraEvent {
            double               ms {};
            std::uintptr_t       camera {};
            std::uint64_t        tick {};
            char                 kind {};
            CutHint              hint {};
            bool                 snapped {};
            float                factor {};
            std::array<float, 3> pos {};
            std::array<float, 3> fwd {};
            Blend                blend {}; ///< On ticks only.
        };

        constexpr std::size_t                    k_camera_events = 2000;
        std::array<CameraEvent, k_camera_events> g_events {};
        std::size_t                              g_event_next  = 0;
        std::size_t                              g_event_count = 0;
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wglobal-constructors"
        const auto g_event_epoch = std::chrono::steady_clock::now();
#pragma clang diagnostic pop

        void record_event(char           kind,
                          std::uintptr_t camera,
                          CutHint        hint,
                          bool           snapped,
                          float          factor,
                          bool           anchored = false) {
            if (!tracing()) {
                return;
            }
            const auto t              = mem::read<LinearTransform>(camera + k_camera_transform);
            g_events.at(g_event_next) = CameraEvent {
                .ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() -
                                                                g_event_epoch)
                          .count(),
                .camera  = camera,
                .tick    = g_tick,
                .kind    = kind,
                .hint    = hint,
                .snapped = snapped,
                .factor  = factor,
                .pos     = {t.trans.at(0), t.trans.at(1), t.trans.at(2)},
                .fwd     = {t.forward.at(0), t.forward.at(1), t.forward.at(2)},
                .blend   = kind == 'T' ? read_blend(camera) : Blend {},
            };
            g_events.at(g_event_next).blend.anchored = anchored;
            g_event_next                             = (g_event_next + 1) % k_camera_events;
            g_event_count                            = std::min(g_event_count + 1, k_camera_events);
        }

        void write_shot(std::uintptr_t camera, const CameraShot &shot) {
            mem::span_at<LinearTransform>(camera + k_camera_transform, 1).front() = shot.transform;
            mem::span_at<float>(camera + k_camera_fov, 1).front()                 = shot.fov;
        }

        // What the game says about the shot the camera just evaluated: a certain cut when the
        // camera was just activated, a possible cut when the newest of its mode states finished its
        // transition without blending (a view switch, which changes the mode of the same camera,
        // but also mode changes that leave the camera where it was). Updates what `state`
        // remembers.
        auto evaluated_cut(std::uintptr_t camera, CameraState &state) -> CutHint {
            const bool is_active = mem::read<std::uint8_t>(camera + k_cinebot_active) != 0;
            const bool activated = is_active && !state.was_active;
            state.was_active     = is_active;
            const CutHint base   = activated ? CutHint::certain : CutHint::none;

            const auto list = camera + k_cinebot_modes;
            const auto tail = mem::read<std::uintptr_t>(list + k_cinebot_modes_tail);
            if (tail == 0 || tail == list) {
                return base;
            }
            const auto mode   = mem::read<std::uintptr_t>(tail + k_cinebot_mode_node_state);
            const auto target = mem::read<std::uintptr_t>(mode + k_cinebot_mode_target);
            const bool jumped = mem::read<std::uint8_t>(mode + k_cinebot_mode_jumped) != 0;
            const bool seen   = mode == state.mode && target == state.mode_target && state.mode_cut;
            state.mode        = mode;
            state.mode_target = target;
            state.mode_cut    = jumped;
            if (base == CutHint::none && jumped && !seen) {
                return CutHint::possible;
            }
            return base;
        }

        // Camera views' post-sim update entry, once at the end of every client tick.
        struct ViewsPostSim {
            [[maybe_unused]] static constexpr std::string_view name = "TickCamera";

            [[maybe_unused]] static void operator()(mem::Registers & /*regs*/) {
                if (!world_frozen()) {
                    ++g_tick;
                }
            }
        };

        // CinebotCamera destructor body, camera in rcx.
        struct ForgetCamera {
            [[maybe_unused]] static constexpr std::string_view name = "TickCamera";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                cameras().erase(regs.rcx);
            }
        };

        // Replaces the Cinebot camera's empty post-sim update: evaluates the shot as the game
        // would every frame and records it, then, unless the camera cut, puts back the shot shown
        // on screen, so that until the next frame's blend everything that reads the camera (the
        // HUD's sway among them, before the cameras' post-frame update) sees what is shown rather
        // than a shot ahead of it.
        void post_sim(std::uintptr_t camera, const void *const info) {
            if (!active() || world_frozen()) {
                return;
            }
            g_evaluating = true;
            g_post_frame(camera, info);
            g_evaluating = false;
            if (cameras().size() > k_max_tracked_cameras) {
                cameras().clear();
            }
            auto         &state = cameras()[camera];
            const CutHint hint  = evaluated_cut(camera, state);
            state.history.on_tick(g_tick,
                                  mem::read<LinearTransform>(camera + k_camera_transform),
                                  mem::read<float>(camera + k_camera_fov),
                                  hint);
            bool anchored = false;
            if (state.history.snapped() && !insert_shot(camera)) {
                if (const auto step = player_vehicle_step()) {
                    anchored = state.history.anchor(step->latest, step->before);
                }
            }
            record_event('T', camera, hint, state.history.snapped(), 0.0F, anchored);
            if (state.history.snapped()) {
                state.shown.reset();
            } else if (state.shown) {
                write_shot(camera, *state.shown);
            }
        }

        // Cinebot camera's post-frame update entry, camera in rcx and info in rdx: unless this is
        // the tick's own evaluation, show the camera between its last two shots and return
        // without evaluating. While the pause has frozen the world, hold the shot shown last
        // instead, since evaluating against frozen cars keeps shaking the camera.
        struct PostFrameEntry {
            [[maybe_unused]] static constexpr std::string_view name = "TickCamera";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (g_evaluating || !registry().enabled<TickCameraHook>()) {
                    return;
                }
                if (world_frozen()) {
                    hold(regs);
                    return;
                }
                if (!active()) {
                    return;
                }
                const auto it = cameras().find(regs.rcx);
                if (it == cameras().end()) {
                    return;
                }
                auto      &state  = it->second;
                const auto factor = mem::read<float>(regs.rdx + k_camera_info_factor);
                state.shown       = state.history.frame(g_tick, factor);
                if (!state.shown) {
                    record_event('R', regs.rcx, CutHint::none, false, factor);
                    return;
                }
                write_shot(regs.rcx, *state.shown);
                record_event('F', regs.rcx, CutHint::none, false, factor);
                regs.rip = g_return;
            }

            // Returns without evaluating, putting back the shot last shown if there is one, else
            // leaving the camera where the game last put it.
            static void hold(mem::Registers &regs) {
                const auto it = cameras().find(regs.rcx);
                if (active() && it != cameras().end() && it->second.shown) {
                    write_shot(regs.rcx, *it->second.shown);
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
            logger::get()->info("[Trace] c {:.1f} {} cam={:#x} tick={} hint={} snap={} k={:.3f} "
                                "pos=({:.2f},{:.2f},{:.2f}) fwd=({:.3f},{:.3f},{:.3f})",
                                e.ms,
                                e.kind,
                                e.camera,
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
                logger::get()->info("[Trace]   mode state={:#x} target={:#x} states={} status={} "
                                    "progress={:.3f} elapsed={:.3f} jumped={} blending={} "
                                    "delay={:.3f} time={:.3f} type={} insert={} anchored={}",
                                    b.state,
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
        const auto stub   = mem::read<std::uintptr_t>(vtable + nr::k_cinebot_slot_post_sim);
        const auto opcode = mem::read<std::uint8_t>(stub);
        if ((opcode != 0xC3 && opcode != 0xC2) ||
            mem::read<std::uintptr_t>(vtable + nr::k_cinebot_slot_post_frame) != post_frame) {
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
        if (!mem::write(vtable + nr::k_cinebot_slot_post_sim,
                        reinterpret_cast<std::uintptr_t>(&nr::post_sim))) {
            logger::get()->error("NFSRivals TickCameraHook: could not patch the Cinebot camera "
                                 "vtable");
            nr::g_post_frame_hook.reset();
            nr::g_tick_hook.reset();
            nr::g_destroy_hook.reset();
            return false;
        }
        logger::get()->info("NFSRivals TickCameraHook: installed (Cinebot vtable 0x{:X})", vtable);
        return true;
    }
} // namespace hooks
