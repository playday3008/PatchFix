#pragma once

#include <cstdint>

#include <bit>
#include <compare>

/// x86 status flags, for replaying the compares that hooks erase.
namespace mem::x86::eflags {
    inline constexpr std::uintptr_t k_cf = 1U << 0U;
    inline constexpr std::uintptr_t k_pf = 1U << 2U;
    inline constexpr std::uintptr_t k_af = 1U << 4U;
    inline constexpr std::uintptr_t k_zf = 1U << 6U;
    inline constexpr std::uintptr_t k_sf = 1U << 7U;
    inline constexpr std::uintptr_t k_of = 1U << 11U;

    /// The status flags a compare writes: CF, PF, AF, ZF, SF and OF.
    inline constexpr std::uintptr_t k_status = k_cf | k_pf | k_af | k_zf | k_sf | k_of;

    /// `rflags` after `comiss a, b`: ZF, PF and CF from the compare, all three set when unordered
    /// (NaN); OF, SF and AF cleared; every other bit kept.
    [[nodiscard]] constexpr auto comiss(std::uintptr_t rflags, float a, float b) -> std::uintptr_t {
        std::uintptr_t flags = rflags & ~k_status;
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

    /// `rflags` after `cmp lhs, rhs` on 16-bit operands: the status flags from the compare,
    /// every other bit kept.
    [[nodiscard]] constexpr auto cmp16(std::uintptr_t rflags, std::uint16_t lhs, std::uint16_t rhs)
        -> std::uintptr_t {
        const std::uint32_t l   = lhs;
        const std::uint32_t r   = rhs;
        const std::uint32_t res = (l - r) & 0xFFFFU;

        std::uintptr_t flags = rflags & ~k_status;
        flags |= l < r ? k_cf : 0;
        flags |= std::popcount(res & 0xFFU) % 2 == 0 ? k_pf : 0;
        flags |= ((l ^ r ^ res) & 0x10U) != 0 ? k_af : 0;
        flags |= res == 0 ? k_zf : 0;
        flags |= (res & 0x8000U) != 0 ? k_sf : 0;
        flags |= ((l ^ r) & (l ^ res) & 0x8000U) != 0 ? k_of : 0;
        return flags;
    }
} // namespace mem::x86::eflags
