#include "games/ac/rogue/hooks/fov_correction.hpp"

#include <atomic>
#include <string_view>
#include <utility>

#include "core/logger.hpp"

#include "core/mem/hook.hpp"

#include "games/ac/rogue/game_data.hpp"
#include "games/ac/rogue/registry.hpp"
#include "games/ac/rogue/structs.hpp"

namespace hooks {
    namespace {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        mem::MidHook g_fov_hook;
#pragma clang diagnostic pop

        using Tag = games::ac::rogue::FOVCorrectionHook;

        struct FOVCorrectionFunctor {
            [[maybe_unused]] static constexpr std::string_view name = "FOVCorrection";

            /// Replays the erased `movss dword ptr [rbx+0x40], xmm6`.
            [[maybe_unused]] static void replay(mem::Registers &regs) {
                reinterpret_cast<games::ac::rogue::View *>(regs.rbx)->fov = regs.xmm6.f32[0];
            }

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (!games::ac::rogue::registry().enabled<Tag>()) {
                    replay(regs);
                    return;
                }

                auto *camera = reinterpret_cast<games::ac::rogue::View *>(regs.rbx);

                float fov = regs.xmm6.f32[0];

                const auto &cfg    = games::ac::rogue::registry().config<Tag>();
                const float aspect = current_aspect().load(std::memory_order_relaxed);
                if (games::ac::rogue::applies_hor_plus(cfg.mode.get(), aspect)) {
                    fov *= games::ac::rogue::compute_hor_plus_correction(aspect);
                }

                fov *= cfg.multiplier.get();

                camera->fov = fov;
            }
        };
    } // namespace

    auto HookTraits<games::ac::rogue::FOVCorrectionHook>::install(const Addrs &addrs) -> bool {
        logger::get()->trace("FOVCorrectionHook: installing at 0x{:X}", addrs.fov_store.value());
        auto addr = addrs.fov_store.value();
        if (auto h = mem::hook::make<FOVCorrectionFunctor>(addr, addr + 5)) {
            g_fov_hook = std::move(*h);
        } else {
            logger::get()->error("FOVCorrectionHook: hook failed: {}", h.error());
            return false;
        }
        logger::get()->trace("FOVCorrectionHook: installed");
        return true;
    }
} // namespace hooks
