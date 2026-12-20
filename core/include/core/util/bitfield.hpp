#pragma once

#include <cstddef>
#include <cstdint>

#include <type_traits>
#include <utility>

namespace util::bitfield::detail {
    /// Smallest of `std::uint8_t` through `std::uint64_t` with at least `Bits` bits. Anything above
    /// 32 picks `std::uint64_t` without checking the 64-bit limit.
    template<std::size_t Bits>
    using uint_for_bits = std::conditional_t<
        (Bits <= 8),
        std::uint8_t,
        std::conditional_t<(Bits <= 16),
                           std::uint16_t,
                           std::conditional_t<(Bits <= 32), std::uint32_t, std::uint64_t>>>;
} // namespace util::bitfield::detail

namespace util::bitfield {
    /// An enum whose last enumerator `_count` gives the number of real enumerators, which must run
    /// contiguously from 0. Only the presence of `_count` is checked.
    template<typename E>
    concept counted_enum = std::is_enum_v<E> && requires { E::_count; };

    /// Smallest unsigned integer with one bit per enumerator of `E`. `E::_count` must not exceed
    /// 64.
    template<counted_enum E>
    using mask_t = detail::uint_for_bits<std::to_underlying(E::_count)>;

    /// Mask with only the bit for `l` set.
    template<counted_enum E>
    constexpr auto bit(E l) -> mask_t<E> {
        return static_cast<mask_t<E>>(static_cast<mask_t<E>>(1) << std::to_underlying(l));
    }

    /// Whether the bit for `l` is set in `mask`.
    template<counted_enum E>
    constexpr auto has(mask_t<E> mask, E l) -> bool {
        return (mask & bit(l)) != 0;
    }

    /// Mask with the bits for the half-open range [`begin`, `end`) set; compile-time only.
    template<counted_enum E>
    consteval auto make(E begin, E end) -> mask_t<E> {
        mask_t<E> mask = 0;
        for (auto i = static_cast<mask_t<E>>(std::to_underlying(begin));
             i < static_cast<mask_t<E>>(std::to_underlying(end));
             ++i) {
            mask |= static_cast<mask_t<E>>(static_cast<mask_t<E>>(1) << i);
        }
        return mask;
    }

    /// Mask with the bit set for every enumerator before `_count`; compile-time only.
    template<counted_enum E>
    consteval auto make_all() -> mask_t<E> {
        return make(static_cast<E>(0), E::_count);
    }
} // namespace util::bitfield
