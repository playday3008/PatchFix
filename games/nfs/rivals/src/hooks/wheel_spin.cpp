#include "games/nfs/rivals/hooks/wheel_spin.hpp"

#include <cstdint>

#include <algorithm>
#include <atomic>
#include <string_view>
#include <utility>

#include "core/logger.hpp"

#include "core/mem/hook.hpp"

#include "games/nfs/rivals/registry.hpp"

namespace games::nfs::rivals {
    namespace {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        mem::MidHook g_hook;
#pragma clang diagnostic pop

        std::atomic<bool> g_logged {false};

        auto active() -> bool {
            auto &reg = registry();
            return reg.enabled<WheelSpinHook>() && reg.enabled<SettingsOverrideHook>() &&
                   reg.config<SettingsOverrideHook>().unlock.get();
        }

        // In the wheel's frame interpolation, wheel in rcx, previous state in r8, latest state in
        // r9 and the factor in xmm11, before the spin quaternion in xmm9 is combined with the
        // steering: replaces it with the spin blended between the two states.
        struct BlendSpin {
            [[maybe_unused]] static constexpr std::string_view name = "WheelSpin";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (!active()) {
                    return;
                }
                const auto axis = mem::read<std::uint32_t>(regs.rcx + k_wheel_spin_axis);
                if (axis > 2) {
                    return;
                }
                const float angle =
                    wheel_spin_angle(mem::read<float>(regs.r8 + k_wheel_state_angle),
                                     mem::read<float>(regs.r9 + k_wheel_state_angle),
                                     mem::read<float>(regs.r8 + k_wheel_state_angular_velocity),
                                     mem::read<float>(regs.r9 + k_wheel_state_angular_velocity),
                                     regs.xmm11.f32[0],
                                     sim_tick_length());
                const auto q = spin_quat(angle, axis);
                std::ranges::copy(q, std::begin(regs.xmm9.f32));
                if (!g_logged.exchange(true, std::memory_order_relaxed)) {
                    logger::get()->info("NFSRivals WheelSpinHook: blending wheel 0x{:X}", regs.rcx);
                }
            }
        };
    } // namespace
} // namespace games::nfs::rivals

namespace hooks {
    auto HookTraits<games::nfs::rivals::WheelSpinHook>::install(const Addrs &addrs) -> bool {
        namespace nr      = games::nfs::rivals;
        const auto site   = addrs.wheel_interpolation_spin.value();
        auto       result = mem::hook::make<nr::BlendSpin>(site);
        if (!result) {
            logger::get()->error("NFSRivals WheelSpinHook: 0x{:X}: {}", site, result.error());
            return false;
        }
        nr::g_hook = std::move(*result);
        logger::get()->info("NFSRivals WheelSpinHook: installed at 0x{:X}", site);
        return true;
    }
} // namespace hooks
