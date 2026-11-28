#include "games/ac/rogue/hooks/viewport_fitting.hpp"

#include <atomic>
#include <string_view>
#include <utility>

#include "core/logger.hpp"

#include "core/mem/hook.hpp"

#include "games/ac/rogue/game_data.hpp"
#include "games/ac/rogue/registry.hpp"
#include "games/ac/rogue/structs.hpp"

namespace hooks {
    auto current_aspect() -> std::atomic<float> & {
        static std::atomic<float> instance {games::game_data<games::ac::Rogue>::k_default_aspect};
        return instance;
    }

    namespace {
        using Data = games::game_data<games::ac::Rogue>;
        using Tag  = games::ac::rogue::ViewportFittingHook;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        mem::MidHook g_ratio_load_hook;
        mem::MidHook g_ratio_mul_hook;
        mem::MidHook g_coord_hook;
#pragma clang diagnostic pop

        struct ViewportRatioLoad {
            [[maybe_unused]] static constexpr std::string_view name = "ViewportFitting/RatioLoad";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (!games::ac::rogue::registry().enabled<Tag>() ||
                    !is_in_game().load(std::memory_order_relaxed)) {
                    regs.xmm0.f32[0] = Data::k_inv_default_aspect;
                    return;
                }
                const float ar = games::ac::rogue::registry().config<Tag>().aspect_ratio.get();
                if (ar > 0.0F) {
                    regs.xmm0.f32[0] = 1.0F / ar;
                    current_aspect().store(ar, std::memory_order_relaxed);
                    return;
                }
                const auto *display =
                    reinterpret_cast<const games::ac::rogue::DisplaySettings *>(regs.rax);
                const float w = display->width;
                const float h = display->height;
                if (w > 0.0F && h > 0.0F) {
                    regs.xmm0.f32[0] = h / w;
                    current_aspect().store(w / h, std::memory_order_relaxed);
                }
            }
        };

        struct ViewportRatioMul {
            [[maybe_unused]] static constexpr std::string_view name = "ViewportFitting/RatioMul";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (!games::ac::rogue::registry().enabled<Tag>() ||
                    !is_in_game().load(std::memory_order_relaxed)) {
                    regs.xmm4.f32[0] *= Data::k_default_aspect;
                    return;
                }
                const float ar = games::ac::rogue::registry().config<Tag>().aspect_ratio.get();
                if (ar > 0.0F) {
                    regs.xmm4.f32[0] *= ar;
                    return;
                }
                const auto *display =
                    reinterpret_cast<const games::ac::rogue::DisplaySettings *>(regs.rax);
                const float w = display->width;
                const float h = display->height;
                if (h > 0.0F) {
                    regs.xmm4.f32[0] *= (w / h);
                }
            }
        };

        struct CoordTransformHook {
            [[maybe_unused]] static constexpr std::string_view name =
                "ViewportFitting/CoordTransform";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                auto *a5 = reinterpret_cast<games::ac::rogue::Vec2f *>(regs.r10);

                if (games::ac::rogue::registry().enabled<Tag>()) {
                    return;
                }

                const float w        = regs.xmm0.f32[0];
                const float h        = regs.xmm1.f32[0];
                const float fitted_h = w * Data::k_inv_default_aspect;
                if (h > fitted_h) {
                    a5->y = regs.xmm3.f32[0] * h / fitted_h;
                } else {
                    a5->x = (w * a5->x) / (h * Data::k_default_aspect);
                }
            }
        };
    } // namespace

    void HookTraits<games::ac::rogue::ViewportFittingHook>::on_reload(const Config &cfg) {
        float ar = cfg.aspect_ratio.get();
        logger::get()->trace("ViewportFittingHook: on_reload aspect_ratio={}", ar);
        if (ar > 0.0F) {
            current_aspect().store(ar, std::memory_order_relaxed);
        }
    }

    auto HookTraits<games::ac::rogue::ViewportFittingHook>::install(const Addrs &addrs) -> bool {
        logger::get()->trace("ViewportFittingHook: installing");
        auto ratio_load = addrs.viewport_ratio_load.value();
        auto ratio_mul  = addrs.viewport_ratio_mul.value();
        if (auto h = mem::hook::make<ViewportRatioLoad>(ratio_load, ratio_load + 8)) {
            g_ratio_load_hook = std::move(*h);
        } else {
            logger::get()->error("ViewportFittingHook: ratio_load hook failed: {}", h.error());
            return false;
        }
        if (auto h = mem::hook::make<ViewportRatioMul>(ratio_mul, ratio_mul + 8)) {
            g_ratio_mul_hook = std::move(*h);
        } else {
            logger::get()->error("ViewportFittingHook: ratio_mul hook failed: {}", h.error());
            return false;
        }
        if (addrs.coord_transform) {
            auto ct = addrs.coord_transform.value();
            if (auto h = mem::hook::make<CoordTransformHook>(ct, ct + 38)) {
                g_coord_hook = std::move(*h);
            } else {
                logger::get()->error("ViewportFittingHook: coord_transform hook failed: {}",
                                     h.error());
                return false;
            }
            logger::get()->trace("ViewportFittingHook: coord_transform at 0x{:X}", ct);
        }
        logger::get()->trace("ViewportFittingHook: installed");
        return true;
    }
} // namespace hooks
