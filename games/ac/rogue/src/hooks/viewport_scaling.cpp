#include "games/ac/rogue/hooks/viewport_scaling.hpp"

#include <atomic>
#include <string_view>
#include <utility>

#include "core/logger.hpp"

#include "core/mem/hook.hpp"

#include "games/ac/rogue/game_data.hpp"
#include "games/ac/rogue/registry.hpp"

namespace hooks {
    namespace {
        using Data = games::game_data<games::ac::Rogue>;
        using Tag  = games::ac::rogue::ViewportScalingHook;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        std::atomic<float> g_active_stretch {0.0F};
        mem::MidHook       g_scaling_branch_hook;
        mem::MidHook       g_scaling_offsets_hook;
#pragma clang diagnostic pop

        struct ViewportScalingBranch {
            [[maybe_unused]] static constexpr std::string_view name = "ViewportScaling/Branch";

            /// Replays the erased stock fit. `movaps xmm6, xmm8` and `movaps xmm7, xmm9` copy the
            /// viewport, then `comiss xmm8, xmm9` with `jbe` picks the arm. Each arm does `mulss`
            /// by 9/16 or 16/9, then `comiss` with `ja` selects the lesser one, and `movaps xmm4`
            /// with `mulss` by 1/720 or 1/1280 gives the UI scale. Full registers are copied
            /// because `movaps` moves all four lanes. No flags are read after the range.
            [[maybe_unused]] static void replay(mem::Registers &regs) {
                const float w = regs.xmm8.f32[0];
                const float h = regs.xmm9.f32[0];
                regs.xmm6     = regs.xmm8;
                regs.xmm7     = regs.xmm9;
                if (w > h) {
                    regs.xmm7 = regs.xmm8;
                    regs.xmm7.f32[0] *= Data::k_inv_default_aspect;
                    regs.xmm7 = (h > regs.xmm7.f32[0]) ? regs.xmm7 : regs.xmm9;
                    regs.xmm4 = regs.xmm7;
                    regs.xmm4.f32[0] *= Data::k_inv_base_height;
                } else {
                    regs.xmm6 = regs.xmm9;
                    regs.xmm6.f32[0] *= Data::k_default_aspect;
                    regs.xmm6 = (w > regs.xmm6.f32[0]) ? regs.xmm6 : regs.xmm8;
                    regs.xmm4 = regs.xmm6;
                    regs.xmm4.f32[0] *= Data::k_inv_base_width;
                }
            }

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const float w = regs.xmm8.f32[0];
                const float h = regs.xmm9.f32[0];

                if (!games::ac::rogue::registry().enabled<Tag>()) {
                    g_active_stretch.store(0.0F, std::memory_order_relaxed);
                    if (w > h) {
                        const float fitted_h = w * Data::k_inv_default_aspect;
                        regs.xmm6.f32[0]     = w;
                        regs.xmm7.f32[0]     = (h < fitted_h) ? h : fitted_h;
                        regs.xmm4.f32[0]     = regs.xmm7.f32[0] * Data::k_inv_base_height;
                    } else {
                        const float fitted_w = h * Data::k_default_aspect;
                        regs.xmm7.f32[0]     = h;
                        regs.xmm6.f32[0]     = (w < fitted_w) ? w : fitted_w;
                        regs.xmm4.f32[0]     = regs.xmm6.f32[0] * Data::k_inv_base_width;
                    }
                    return;
                }

                const float scale_w = w * Data::k_inv_base_width;
                const float scale_h = h * Data::k_inv_base_height;

                const auto &cfg = games::ac::rogue::registry().config<Tag>();

                if (scale_w <= scale_h) {
                    const float stretch = cfg.ui_stretch_v.get();
                    g_active_stretch.store(stretch, std::memory_order_relaxed);
                    const float fitted_h  = w * Data::k_inv_default_aspect;
                    const float clamped_h = (h < fitted_h) ? h : fitted_h;
                    regs.xmm6.f32[0]      = w;
                    regs.xmm7.f32[0]      = clamped_h + (stretch * (h - clamped_h));
                    regs.xmm4.f32[0]      = regs.xmm7.f32[0] * Data::k_inv_base_height;
                } else {
                    const float stretch = cfg.ui_stretch_h.get();
                    g_active_stretch.store(stretch, std::memory_order_relaxed);
                    const float fitted_w  = h * Data::k_default_aspect;
                    const float clamped_w = (w < fitted_w) ? w : fitted_w;
                    regs.xmm7.f32[0]      = h;
                    regs.xmm6.f32[0]      = clamped_w + (stretch * (w - clamped_w));
                    regs.xmm4.f32[0]      = regs.xmm6.f32[0] * Data::k_inv_base_width;
                }
            }
        };

        struct ScalingOffsetsHook {
            [[maybe_unused]] static constexpr std::string_view name = "ViewportScaling/Offsets";

            /// Replays the erased `movss [rsp+30h], xmm1`, `mulss xmm0, [rip+disp32]` (0.5) and
            /// `movss [rsp+34h], xmm0`.
            [[maybe_unused]] static void replay(mem::Registers &regs) {
                *reinterpret_cast<float *>(regs.rsp + 0x30) = regs.xmm1.f32[0];
                regs.xmm0.f32[0] *= 0.5F;
                *reinterpret_cast<float *>(regs.rsp + 0x34) = regs.xmm0.f32[0];
            }

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const float fade = 1.0F - g_active_stretch.load(std::memory_order_relaxed);

                const float offset_x = regs.xmm1.f32[0] * fade;
                const float offset_y = regs.xmm0.f32[0] * 0.5F * fade;

                *reinterpret_cast<float *>(regs.rsp + 0x30) = offset_x;
                *reinterpret_cast<float *>(regs.rsp + 0x34) = offset_y;
            }
        };
    } // namespace

    auto HookTraits<games::ac::rogue::ViewportScalingHook>::install(const Addrs &addrs) -> bool {
        logger::get()->trace("ViewportScalingHook: installing");
        auto start = addrs.scaling_branch_start.value();
        auto end   = addrs.scaling_branch_end.value();
        if (end <= start) {
            logger::get()->trace("ViewportScalingHook: invalid range 0x{:X}-0x{:X}", start, end);
            return false;
        }
        if (auto h = mem::hook::make<ViewportScalingBranch>(start, end)) {
            g_scaling_branch_hook = std::move(*h);
        } else {
            logger::get()->error("ViewportScalingHook: scaling_branch hook failed: {}", h.error());
            return false;
        }
        if (addrs.scaling_offsets) {
            auto offsets = addrs.scaling_offsets.value();
            if (auto h = mem::hook::make<ScalingOffsetsHook>(offsets, offsets + 20)) {
                g_scaling_offsets_hook = std::move(*h);
            } else {
                logger::get()->error("ViewportScalingHook: scaling_offsets hook failed: {}",
                                     h.error());
                return false;
            }
            logger::get()->trace("ViewportScalingHook: scaling_offsets at 0x{:X}", offsets);
        }
        logger::get()->trace("ViewportScalingHook: installed");
        return true;
    }
} // namespace hooks
