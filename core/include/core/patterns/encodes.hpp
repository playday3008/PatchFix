#pragma once

#include <cstddef>
#include <cstdint>

#include <string_view>

namespace patterns {
    namespace detail {
        /// Value of the hex digit `c`, or -1 when it is not one.
        constexpr auto hex_digit(char c) -> int {
            if (c >= '0' && c <= '9') {
                return c - '0';
            }
            if (c >= 'A' && c <= 'F') {
                return c - 'A' + 10;
            }
            if (c >= 'a' && c <= 'f') {
                return c - 'a' + 10;
            }
            return -1;
        }
    } // namespace detail

    /// Whether the IDA-style `pattern` (single-space separated hex bytes, `?` or `??` for a
    /// wildcard) holds `value` as a `width`-byte little-endian integer starting at byte index `at`.
    /// False when any of the bytes is missing or a wildcard, a token is malformed, `width` is
    /// outside 1..8, or `value` does not fit in `width` bytes. Usable in `static_assert`, so a
    /// layout offset written into a signature can be checked against the generated struct.
    constexpr auto
        encodes(std::string_view pattern, std::size_t at, std::uint64_t value, std::size_t width)
            -> bool {
        if (width < 1 || width > 8) {
            return false;
        }
        if (width < 8 && (value >> (width * 8)) != 0) {
            return false;
        }

        std::size_t   index = 0;
        std::size_t   pos   = 0;
        std::uint64_t found = 0;
        while (pos < pattern.size()) {
            std::size_t end = pattern.find(' ', pos);
            if (end == std::string_view::npos) {
                end = pattern.size();
            }
            const std::string_view token = pattern.substr(pos, end - pos);

            if (index >= at && index - at < width) {
                const int hi = token.size() == 2 ? detail::hex_digit(token.at(0)) : -1;
                const int lo = token.size() == 2 ? detail::hex_digit(token.at(1)) : -1;
                if (hi < 0 || lo < 0) {
                    return false;
                }
                found |= static_cast<std::uint64_t>((hi * 16) + lo) << ((index - at) * 8);
            }

            ++index;
            pos = end + 1;
        }

        return index >= at && index - at >= width && found == value;
    }
} // namespace patterns
