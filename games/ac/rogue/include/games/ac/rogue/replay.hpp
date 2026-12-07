#pragma once

#include <cstdint>

#include <compare>

#include "core/mem/hook.hpp"

#include "games/ac/rogue/game_data.hpp"
#include "games/ac/rogue/structs.hpp"

/// Emulations of instructions that hooks erase, run when a hook is off or faults.
namespace games::ac::rogue::replay {
    inline constexpr std::uintptr_t k_cf = 1U << 0U;
    inline constexpr std::uintptr_t k_pf = 1U << 2U;
    inline constexpr std::uintptr_t k_af = 1U << 4U;
    inline constexpr std::uintptr_t k_zf = 1U << 6U;
    inline constexpr std::uintptr_t k_sf = 1U << 7U;
    inline constexpr std::uintptr_t k_of = 1U << 11U;

    /// `rflags` after `comiss a, b`: ZF, PF and CF from the compare, all three set when unordered
    /// (NaN); OF, SF and AF cleared; every other bit kept.
    [[nodiscard]] constexpr auto comiss_flags(std::uintptr_t rflags, float a, float b)
        -> std::uintptr_t {
        std::uintptr_t flags = rflags & ~(k_cf | k_pf | k_af | k_zf | k_sf | k_of);
        const auto     order = a <=> b;
        if (order == std::partial_ordering::unordered) {
            flags |= k_zf | k_pf | k_cf;
        } else if (order < 0) {
            flags |= k_cf;
        } else if (order == 0) {
            flags |= k_zf;
        }
        return flags;
    }

    /// `comiss xmm1, xmm0; jae +2; mov edx, esi`.
    ///
    /// Unordered (NaN) compares leave CF set, so the `mov` runs for them too.
    inline void display_flag(mem::Registers &regs) {
        regs.rflags = comiss_flags(regs.rflags, regs.xmm1.f32[0], regs.xmm0.f32[0]);
        if ((regs.rflags & k_cf) != 0) {
            regs.rdx = static_cast<std::uint32_t>(regs.rsi);
        }
    }

    /// `movaps xmm2, xmm0` and `mulss xmm2, [rip+disp32]` (9/16), then `comiss xmm1, xmm2` with
    /// its `ja` taken to `mulss xmm3, xmm1`, `divss xmm3, xmm2` and `movss [r10+4], xmm3` or else
    /// `mulss xmm0, [r10]`, `mulss xmm1, [rip+disp32]` (16/9) together with `divss xmm0, xmm1` and
    /// `movss [r10], xmm0`.
    ///
    /// The `ja` target lies before the hook and both paths end in `ret`, with `end` on the
    /// fall-through `ret`, so the target block runs here in place of a rip redirect. An unordered
    /// (NaN) compare does not take the `ja`.
    inline void coord_transform(mem::Registers &regs) {
        using Data = games::game_data<games::ac::Rogue>;

        auto *const a5 = reinterpret_cast<Vec2f *>(regs.r10);

        regs.xmm2 = regs.xmm0;
        regs.xmm2.f32[0] *= Data::k_inv_default_aspect;

        regs.rflags = comiss_flags(regs.rflags, regs.xmm1.f32[0], regs.xmm2.f32[0]);
        if ((regs.rflags & (k_cf | k_zf)) == 0) {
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
} // namespace games::ac::rogue::replay
