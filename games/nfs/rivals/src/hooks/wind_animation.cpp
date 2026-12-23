#include "games/nfs/rivals/hooks/wind_animation.hpp"

#include <cstdint>

#include <array>
#include <atomic>
#include <chrono>
#include <string_view>
#include <utility>

#include "core/logger.hpp"

#include "core/mem/hook.hpp"

#include "games/nfs/rivals/registry.hpp"

namespace games::nfs::rivals {
    namespace {
        using Clock = std::chrono::steady_clock;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        mem::MidHook                g_update_hook;
        std::array<mem::MidHook, 4> g_step_hooks;
#pragma clang diagnostic pop
        Clock::time_point g_last_update {}; ///< Main thread only.

        /// Seconds between the last two client updates. Written by the main thread, read by the
        /// render threads that build meshes.
        std::atomic<float> g_frame_time {k_wind_frame_time};

        auto active() -> bool {
            auto &reg = registry();
            return reg.enabled<WindAnimationHook>() && reg.enabled<SettingsOverrideHook>() &&
                   reg.config<SettingsOverrideHook>().unlock.get();
        }

        // Client update entry, once per frame.
        struct ClientUpdate {
            [[maybe_unused]] static constexpr std::string_view name = "WindAnimation";

            [[maybe_unused]] static void operator()(mem::Registers & /*regs*/) {
                const auto now  = Clock::now();
                const auto last = std::exchange(g_last_update, now);
                if (last != Clock::time_point {}) {
                    g_frame_time.store(std::chrono::duration<float>(now - last).count(),
                                       std::memory_order_relaxed);
                }
            }
        };

        auto scale() -> float {
            return wind_step_scale(g_frame_time.load(std::memory_order_relaxed));
        }

        // Before the wind step in xmm2 is added to the mesh's phase.
        struct StepXmm2 {
            [[maybe_unused]] static constexpr std::string_view name = "WindAnimation";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (active()) {
                    regs.xmm2.f32[0] *= scale();
                }
            }
        };

        // Before the wind step in xmm5 is added to the mesh's phase.
        struct StepXmm5 {
            [[maybe_unused]] static constexpr std::string_view name = "WindAnimation";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (active()) {
                    regs.xmm5.f32[0] *= scale();
                }
            }
        };

        template<typename Functor>
        auto install_one(mem::MidHook &slot, std::uintptr_t addr) -> bool {
            auto result = mem::hook::make<Functor>(addr);
            if (!result) {
                logger::get()->error("NFSRivals WindAnimationHook: 0x{:X}: {}",
                                     addr,
                                     result.error());
                return false;
            }
            slot = std::move(*result);
            return true;
        }
    } // namespace
} // namespace games::nfs::rivals

namespace hooks {
    auto HookTraits<games::nfs::rivals::WindAnimationHook>::install(const Addrs &addrs) -> bool {
        namespace nr = games::nfs::rivals;
        auto &steps  = nr::g_step_hooks;
        if (!nr::install_one<nr::ClientUpdate>(nr::g_update_hook, addrs.client_update.value()) ||
            !nr::install_one<nr::StepXmm2>(steps.at(0), addrs.wind_rigid_step.value()) ||
            !nr::install_one<nr::StepXmm2>(steps.at(1), addrs.wind_rigid_step_2.value()) ||
            !nr::install_one<nr::StepXmm5>(steps.at(2), addrs.wind_static_step.value()) ||
            !nr::install_one<nr::StepXmm2>(steps.at(3), addrs.wind_static_step_2.value())) {
            for (auto &hook : steps) {
                hook.reset();
            }
            nr::g_update_hook.reset();
            return false;
        }
        logger::get()->info("NFSRivals WindAnimationHook: installed");
        return true;
    }
} // namespace hooks
