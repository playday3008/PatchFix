#include "games/ac/rogue/hooks/fps_unlock.hpp"

#include <cstdint>

#include <algorithm>

#include "core/logger.hpp"

#include "core/mem/insn.hpp"
#include "core/mem/write.hpp"
#include "core/win32/timer_resolution.hpp"

#include "games/ac/rogue/registry.hpp"
#include "games/ac/rogue/structs.hpp"

namespace hooks {
    namespace {
        using Tag = games::ac::rogue::FPSUnlockHook;

        games::ac::rogue::FrameTiming *g_frame_timing = nullptr;

        // The global that holds the FrameTiming pointer. The game creates the
        // instance during startup, which can be after the hooks install.
        std::uintptr_t g_frame_timing_global = 0;

        // The frame deadline period in milliseconds, read by the mulss inside
        // UpdateFrameTiming. Sole reference in the binary, so it is ours to retune.
        std::uintptr_t g_cap_period = 0;

        constexpr float         k_min_fps    = 1.0F;
        constexpr std::uint32_t k_mode_vsync = 2;

        // Looks up the FrameTiming instance once the game has created it. Only
        // the pending deadline reset needs it; the period lives in the binary.
        auto resolve_frame_timing() -> games::ac::rogue::FrameTiming * {
            if (g_frame_timing != nullptr || g_frame_timing_global == 0) {
                return g_frame_timing;
            }

            auto ft_ptr = mem::read<std::uintptr_t>(g_frame_timing_global);
            if (ft_ptr == 0) {
                return nullptr;
            }

            g_frame_timing = reinterpret_cast<games::ac::rogue::FrameTiming *>(ft_ptr);
            logger::get()->trace("FPSUnlockHook: FrameTiming instance at 0x{:X} "
                                 "(timing_mode={}, fixed_rate={:.1f})",
                                 ft_ptr,
                                 g_frame_timing->timing_mode,
                                 g_frame_timing->fixed_rate);

            // The constructor sets vsync mode and nothing in the game writes the field
            // afterwards. Any other value means the period below paces nothing.
            if (g_frame_timing->timing_mode != k_mode_vsync) {
                logger::get()->warn("FPSUnlockHook: unexpected timing_mode={}, expected {}",
                                    g_frame_timing->timing_mode,
                                    k_mode_vsync);
            }
            return g_frame_timing;
        }

        void apply_fps_patch(float target) {
            if (g_cap_period == 0) {
                return;
            }

            target = std::max(target, 0.0F);

            // In vsync mode the deadline is current_time + trunc(ticks_per_ms *
            // period), so the period alone paces the game and the engine keeps its
            // own measured delta. A period of zero leaves the deadline at "now",
            // which the wait loop never has to wait for.
            float period = target < k_min_fps ? 0.0F : 1000.0F / target;

            // Only the capped path sleeps. Raising the process timer resolution
            // while uncapped changes Sleep() granularity for every other thread
            // in the game and paces nothing.
            if (period == 0.0F) {
                win32::timer_resolution::restore();
            } else if (win32::timer_resolution::raise()) {
                logger::get()->trace("FPSUnlockHook: timer resolution raised to 1 ms");
            } else {
                logger::get()->warn("FPSUnlockHook: failed to raise timer resolution");
            }

            if (!mem::write<float>(g_cap_period, period)) {
                logger::get()->error("FPSUnlockHook: failed to write cap period");
                return;
            }

            // The pending deadline was computed from the previous period and would
            // stall the wait loop once before the next frame recomputes it. Before
            // the game creates FrameTiming there is no deadline yet.
            if (auto *frame_timing = resolve_frame_timing(); frame_timing != nullptr) {
                frame_timing->target_time = 0;
            }

            if (period == 0.0F) {
                logger::get()->trace("FPSUnlockHook: uncapped (period=0.0)");
            } else {
                logger::get()->trace("FPSUnlockHook: capped to {:.1f} FPS (period={:.4f} ms)",
                                     target,
                                     period);
            }
        }
    } // namespace

    void HookTraits<games::ac::rogue::FPSUnlockHook>::on_reload(const Config &cfg) {
        float target = cfg.target.get();
        logger::get()->trace("FPSUnlockHook: on_reload target={}", target);
        apply_fps_patch(target);
    }

    auto HookTraits<games::ac::rogue::FPSUnlockHook>::install(const Addrs &addrs) -> bool {
        auto thunk_addr  = addrs.fps_timing_ptr.value();
        auto global_addr = mem::insn::read_rel(thunk_addr + 3);
        logger::get()->trace("FPSUnlockHook: FrameTiming global at 0x{:X}", global_addr);

        g_frame_timing_global = global_addr;

        // The hooks can install before the game creates FrameTiming. The period
        // below is a constant in the binary and paces every frame once the
        // instance exists, so a missing instance is not a failure.
        if (resolve_frame_timing() == nullptr) {
            logger::get()->info("FPSUnlockHook: FrameTiming not created yet; "
                                "the cap period applies from its first frame");
        }

        g_cap_period = mem::insn::read_rel(addrs.fps_cap_mulss.value() + 4);
        logger::get()->trace("FPSUnlockHook: cap period at 0x{:X} ({:.6f} ms)",
                             g_cap_period,
                             mem::read<float>(g_cap_period));

        apply_fps_patch(games::ac::rogue::registry().config<Tag>().target.get());

        logger::get()->trace("FPSUnlockHook: installed");
        return true;
    }
} // namespace hooks
