#include "games/nfs/rivals/hooks/engine_sound.hpp"

#include <cstdint>

#include <algorithm>
#include <string_view>
#include <utility>

#include "core/logger.hpp"

#include "core/mem/hook.hpp"
#include "core/mem/write.hpp"

#include "games/nfs/rivals/registry.hpp"

namespace games::nfs::rivals {
    namespace {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        mem::MidHook g_hook;
#pragma clang diagnostic pop

        // In the Ginsu player's render, on the audio thread, after a changed target frequency
        // restarted the slew: player in rbx, the slew's full length in samples in xmm3, also
        // just stored as the samples remaining.
        struct SlewRestart {
            [[maybe_unused]] static constexpr std::string_view name = "EngineSound";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (!registry().enabled<EngineSoundHook>()) {
                    return;
                }
                const float total = regs.xmm3.f32[0];
                const auto  block = mem::read<std::int32_t>(regs.rbx + k_ginsu_samples_requested);
                mem::span_at<float>(regs.rbx + k_ginsu_slew_remaining, 1).front() =
                    std::max(total - static_cast<float>(block), 0.0F);
            }
        };
    } // namespace
} // namespace games::nfs::rivals

namespace hooks {
    auto HookTraits<games::nfs::rivals::EngineSoundHook>::install(const Addrs &addrs) -> bool {
        const auto addr   = addrs.ginsu_slew_restart.value();
        auto       result = mem::hook::make<games::nfs::rivals::SlewRestart>(addr);
        if (!result) {
            logger::get()->error("NFSRivals EngineSoundHook: {}", result.error());
            return false;
        }
        games::nfs::rivals::g_hook = std::move(*result);

        logger::get()->info("NFSRivals EngineSoundHook: installed at 0x{:X}", addr);
        return true;
    }
} // namespace hooks
