#include "games/ac/rogue/hooks/viewport_fitting.hpp"

#include <cstdint>

#include <atomic>
#include <compare>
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

            /// Replays the erased `movss xmm0, [rip+disp32]` (9/16), which also zeroes the upper
            /// lanes of xmm0.
            [[maybe_unused]] static void replay(mem::Registers &regs) {
                regs.xmm0.f32[0] = Data::k_inv_default_aspect;
                regs.xmm0.u32[1] = 0;
                regs.xmm0.u32[2] = 0;
                regs.xmm0.u32[3] = 0;
            }

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (!games::ac::rogue::registry().enabled<Tag>() ||
                    !is_in_game().load(std::memory_order_relaxed)) {
                    replay(regs);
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
                } else {
                    replay(regs);
                }
            }
        };

        struct ViewportRatioMul {
            [[maybe_unused]] static constexpr std::string_view name = "ViewportFitting/RatioMul";

            /// Replays the erased `mulss xmm4, [rip+disp32]` (16/9).
            [[maybe_unused]] static void replay(mem::Registers &regs) {
                regs.xmm4.f32[0] *= Data::k_default_aspect;
            }

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (!games::ac::rogue::registry().enabled<Tag>() ||
                    !is_in_game().load(std::memory_order_relaxed)) {
                    replay(regs);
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
                } else {
                    replay(regs);
                }
            }
        };

        struct CoordTransformHook {
            [[maybe_unused]] static constexpr std::string_view name =
                "ViewportFitting/CoordTransform";

            /// Replays the erased `movaps xmm2, xmm0` and `mulss xmm2, [rip+disp32]` (9/16), then
            /// `comiss xmm1, xmm2` with its `ja` taken to `mulss xmm3, xmm1`, `divss xmm3, xmm2`
            /// and `movss [r10+4], xmm3` or else `mulss xmm0, [r10]`, `mulss xmm1, [rip+disp32]`
            /// (16/9) together with `divss xmm0, xmm1` and `movss [r10], xmm0`.
            ///
            /// The `ja` target lies before the hook and both paths end in `ret`, with `end` on the
            /// fall-through `ret`, so the target block runs here in place of a rip redirect. An
            /// unordered (NaN) compare does not take the `ja`.
            [[maybe_unused]] static void replay(mem::Registers &regs) {
                constexpr std::uintptr_t k_cf = 1U << 0U;
                constexpr std::uintptr_t k_pf = 1U << 2U;
                constexpr std::uintptr_t k_af = 1U << 4U;
                constexpr std::uintptr_t k_zf = 1U << 6U;
                constexpr std::uintptr_t k_sf = 1U << 7U;
                constexpr std::uintptr_t k_of = 1U << 11U;

                auto *a5 = reinterpret_cast<games::ac::rogue::Vec2f *>(regs.r10);

                regs.xmm2 = regs.xmm0;
                regs.xmm2.f32[0] *= Data::k_inv_default_aspect;

                const float    h        = regs.xmm1.f32[0];
                const float    fitted_h = regs.xmm2.f32[0];
                std::uintptr_t flags    = regs.rflags & ~(k_cf | k_pf | k_af | k_zf | k_sf | k_of);
                const auto     order    = h <=> fitted_h;
                if (order == std::partial_ordering::unordered) {
                    flags |= k_zf | k_pf | k_cf;
                } else if (order < 0) {
                    flags |= k_cf;
                } else if (order == 0) {
                    flags |= k_zf;
                }
                regs.rflags = flags;

                if ((flags & (k_cf | k_zf)) == 0) {
                    regs.xmm3.f32[0] *= regs.xmm1.f32[0];
                    regs.xmm3.f32[0] /= regs.xmm2.f32[0];
                    a5->y = regs.xmm3.f32[0];
                } else {
                    regs.xmm0.f32[0] *= a5->x;
                    regs.xmm1.f32[0] *= Data::k_default_aspect;
                    regs.xmm0.f32[0] /= regs.xmm1.f32[0];
                    a5->x = regs.xmm0.f32[0];
                }
            }

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (games::ac::rogue::registry().enabled<Tag>()) {
                    return;
                }
                replay(regs);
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
