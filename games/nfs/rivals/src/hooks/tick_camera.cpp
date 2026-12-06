#include "games/nfs/rivals/hooks/tick_camera.hpp"

#include <cstdint>

#include <optional>
#include <string_view>
#include <unordered_map>
#include <utility>

#include "core/logger.hpp"

#include "core/mem/hook.hpp"
#include "core/mem/insn.hpp"
#include "core/mem/write.hpp"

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
        PostFrame      g_post_frame = nullptr;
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

        void write_shot(std::uintptr_t camera, const CameraShot &shot) {
            mem::span_at<LinearTransform>(camera + k_camera_transform, 1).front() = shot.transform;
            mem::span_at<float>(camera + k_camera_fov, 1).front()                 = shot.fov;
        }

        // Whether the shot the camera just evaluated is a cut: the camera was just activated, or
        // the newest of its mode states finished its transition without blending (a view switch,
        // which changes the mode of the same camera). Updates what `state` remembers.
        auto evaluated_cut(std::uintptr_t camera, CameraState &state) -> bool {
            const bool is_active = mem::read<std::uint8_t>(camera + k_cinebot_active) != 0;
            bool       cut       = is_active && !state.was_active;
            state.was_active     = is_active;

            const auto list = camera + k_cinebot_modes;
            const auto tail = mem::read<std::uintptr_t>(list + k_cinebot_modes_tail);
            if (tail == 0 || tail == list) {
                return cut;
            }
            const auto mode   = mem::read<std::uintptr_t>(tail + k_cinebot_mode_node_state);
            const auto target = mem::read<std::uintptr_t>(mode + k_cinebot_mode_target);
            const bool jumped = mem::read<std::uint8_t>(mode + k_cinebot_mode_jumped) != 0;
            const bool seen   = mode == state.mode && target == state.mode_target && state.mode_cut;
            cut               = cut || (jumped && !seen);
            state.mode        = mode;
            state.mode_target = target;
            state.mode_cut    = jumped;
            return cut;
        }

        // Camera views' post-sim update entry, once at the end of every client tick.
        struct ViewsPostSim {
            [[maybe_unused]] static constexpr std::string_view name = "TickCamera";

            [[maybe_unused]] static void operator()(mem::Registers & /*regs*/) { ++g_tick; }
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
            if (!active()) {
                return;
            }
            g_evaluating = true;
            g_post_frame(camera, info);
            g_evaluating = false;
            if (cameras().size() > k_max_tracked_cameras) {
                cameras().clear();
            }
            auto      &state = cameras()[camera];
            const bool cut   = evaluated_cut(camera, state);
            state.history.on_tick(g_tick,
                                  mem::read<LinearTransform>(camera + k_camera_transform),
                                  mem::read<float>(camera + k_camera_fov),
                                  cut);
            if (cut) {
                state.shown.reset();
            } else if (state.shown) {
                write_shot(camera, *state.shown);
            }
        }

        // Cinebot camera's post-frame update entry, camera in rcx and info in rdx: unless this is
        // the tick's own evaluation, show the camera between its last two shots and return
        // without evaluating.
        struct PostFrameEntry {
            [[maybe_unused]] static constexpr std::string_view name = "TickCamera";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (g_evaluating || !active()) {
                    return;
                }
                const auto it = cameras().find(regs.rcx);
                if (it == cameras().end()) {
                    return;
                }
                auto &state = it->second;
                state.shown =
                    state.history.frame(g_tick, mem::read<float>(regs.rdx + k_camera_info_factor));
                if (!state.shown) {
                    return;
                }
                write_shot(regs.rcx, *state.shown);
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
