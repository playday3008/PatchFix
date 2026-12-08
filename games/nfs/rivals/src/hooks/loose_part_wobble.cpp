#include "games/nfs/rivals/hooks/loose_part_wobble.hpp"

#include <algorithm>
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

        // In the hinge update, where every branch of the amplitude curve lookup meets: amplitude
        // in xmm10, the frame time the update was given in xmm6.
        struct WobbleAmplitude {
            [[maybe_unused]] static constexpr std::string_view name = "LoosePartWobble";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                // Turned off at runtime, the hook leaves the hinge to the game, frozen world or
                // not.
                auto &reg = registry();
                if (!reg.enabled<LoosePartWobbleHook>()) {
                    return;
                }
                // While the world is frozen the hinge still gets the real frame time; with no
                // time and no wobble, its angle, swing and phase stay as they are.
                if (world_frozen()) {
                    regs.xmm6.f32[0]  = 0.0F;
                    regs.xmm10.f32[0] = 0.0F;
                    return;
                }
                if (!reg.enabled<SettingsOverrideHook>() ||
                    !reg.config<SettingsOverrideHook>().unlock.get()) {
                    return;
                }
                const float dt = regs.xmm6.f32[0];
                regs.xmm10.f32[0] *= std::clamp(dt / k_loose_part_frame_time, 0.0F, 1.0F);
            }
        };
    } // namespace
} // namespace games::nfs::rivals

namespace hooks {
    auto HookTraits<games::nfs::rivals::LoosePartWobbleHook>::install(const Addrs &addrs) -> bool {
        const auto addr   = addrs.loose_part_wobble_amplitude.value();
        auto       result = mem::hook::make<games::nfs::rivals::WobbleAmplitude>(addr);
        if (!result) {
            logger::get()->error("NFSRivals LoosePartWobbleHook: {}", result.error());
            return false;
        }
        games::nfs::rivals::g_hook = std::move(*result);

        logger::get()->info("NFSRivals LoosePartWobbleHook: installed at 0x{:X}", addr);
        return true;
    }
} // namespace hooks
