#pragma once

#include <cstdint>

#include <bit>

namespace games::ac::syndicate {
    inline constexpr std::uint32_t k_cf = 0x1U;
    inline constexpr std::uint32_t k_pf = 0x4U;
    inline constexpr std::uint32_t k_af = 0x10U;
    inline constexpr std::uint32_t k_zf = 0x40U;
    inline constexpr std::uint32_t k_sf = 0x80U;
    inline constexpr std::uint32_t k_of = 0x800U;

    /// The EFLAGS bits `cmp16_flags` computes: CF, PF, AF, ZF, SF and OF.
    inline constexpr std::uint32_t k_cmp_flags_mask = k_cf | k_pf | k_af | k_zf | k_sf | k_of;

    /// The CF, PF, AF, ZF, SF and OF that `cmp lhs, rhs` produces on 16-bit operands, in their
    /// EFLAGS bit positions. Every other bit is zero.
    constexpr auto cmp16_flags(std::uint16_t lhs, std::uint16_t rhs) -> std::uint32_t {
        const std::uint32_t l   = lhs;
        const std::uint32_t r   = rhs;
        const std::uint32_t res = (l - r) & 0xFFFFU;

        std::uint32_t flags = 0;
        flags |= l < r ? k_cf : 0;
        flags |= std::popcount(res & 0xFFU) % 2 == 0 ? k_pf : 0;
        flags |= ((l ^ r ^ res) & 0x10U) != 0 ? k_af : 0;
        flags |= res == 0 ? k_zf : 0;
        flags |= (res & 0x8000U) != 0 ? k_sf : 0;
        flags |= ((l ^ r) & (l ^ res) & 0x8000U) != 0 ? k_of : 0;
        return flags;
    }
} // namespace games::ac::syndicate
