#include "games/ac/rogue/hooks/fov_correction.hpp"

#include <cmath>

#include <atomic>
#include <string_view>
#include <utility>

#include "core/logger.hpp"

#include "core/mem/hook.hpp"

#include "games/ac/rogue/game_data.hpp"
#include "games/ac/rogue/registry.hpp"
#include "games/ac/rogue/structs.hpp"

auto games::ac::rogue::compute_hor_plus_correction() -> float {
    using Data = games::game_data<games::ac::Rogue>;

    const float aspect = hooks::current_aspect().load(std::memory_order_relaxed);
    if (aspect <= 0.0F || std::abs(aspect - Data::k_default_aspect) < Data::k_float_tolerance) {
        return 1.0F;
    }

    const float ratio     = Data::k_default_aspect / aspect;
    const float corrected = 2.0F * std::atan(Data::k_fov_base_zoom * ratio);
    const float original  = 2.0F * std::atan(Data::k_fov_base_zoom);
    if (std::abs(original) < Data::k_float_tolerance) {
        return 1.0F;
    }
    return corrected / original;
}

namespace hooks {
    using games::ac::rogue::FovMode;

    namespace {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        mem::MidHook g_fov_hook;
#pragma clang diagnostic pop

        using Data = games::game_data<games::ac::Rogue>;
        using Tag  = games::ac::rogue::FOVCorrectionHook;

        struct FOVCorrectionFunctor {
            [[maybe_unused]] static constexpr std::string_view name = "FOVCorrection";

            /// Replays the erased `movss dword ptr [rbx+0x40], xmm6`.
            [[maybe_unused]] static void replay(mem::Registers &regs) {
                reinterpret_cast<games::ac::rogue::CameraSettings *>(regs.rbx)->fov =
                    regs.xmm6.f32[0];
            }

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (!games::ac::rogue::registry().enabled<Tag>()) {
                    replay(regs);
                    return;
                }

                auto *camera = reinterpret_cast<games::ac::rogue::CameraSettings *>(regs.rbx);

                float fov = regs.xmm6.f32[0];

                const auto &cfg            = games::ac::rogue::registry().config<Tag>();
                auto        mode           = cfg.mode.get();
                bool        apply_hor_plus = false;
                switch (mode) {
                    case FovMode::Auto:
                        apply_hor_plus = (current_aspect().load(std::memory_order_relaxed) <
                                          Data::k_default_aspect);
                        break;
                    case FovMode::VertPlus:
                        break;
                    case FovMode::HorPlus:
                        apply_hor_plus = true;
                        break;
                    case FovMode::_count:
                    default:
                        std::unreachable();
                }
                if (apply_hor_plus) {
                    fov *= games::ac::rogue::compute_hor_plus_correction();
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
