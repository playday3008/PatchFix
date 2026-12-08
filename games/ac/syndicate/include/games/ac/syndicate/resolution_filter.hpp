#pragma once

#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <array>
#include <numeric>
#include <optional>
#include <span>
#include <string_view>
#include <system_error>

#include "core/hooks/registry/parsers.hpp"

namespace games::ac::syndicate {
    /// An aspect ratio in lowest terms.
    struct Ratio {
        std::uint32_t w = 0;
        std::uint32_t h = 0;
    };

    /// Fixed-capacity so it stays trivially copyable and fits `ini_field`'s atomic.
    struct HiddenRatios {
        std::array<Ratio, 8> items {};
        std::size_t          count   = 0;
        std::size_t          skipped = 0; ///< Non-blank entries that were invalid or past capacity.
    };

    namespace detail {
        inline auto parse_ratio(std::string_view token) -> std::optional<Ratio> {
            const auto sep = token.find_first_of(":xX");
            if (sep == std::string_view::npos) {
                return std::nullopt;
            }
            std::array<std::uint32_t, 2>          parts {};
            const std::array<std::string_view, 2> halves {
                hooks::detail::trim(token.substr(0, sep)),
                hooks::detail::trim(token.substr(sep + 1)),
            };
            for (std::size_t i = 0; i < parts.size(); ++i) {
                auto [ptr, ec] = hooks::detail::sv_from_chars(halves.at(i), parts.at(i));
                if (ec != std::errc {} || !hooks::detail::consumed_all(halves.at(i), ptr) ||
                    parts.at(i) == 0) {
                    return std::nullopt;
                }
            }
            const auto g = std::gcd(parts.at(0), parts.at(1));
            return Ratio {.w = parts.at(0) / g, .h = parts.at(1) / g};
        }
    } // namespace detail

    /// Parses a comma-separated list of `W:H` or `WxH` ratios. Blank entries are ignored; invalid
    /// entries and entries past the capacity are skipped and counted in `skipped`.
    inline auto parse_hidden_ratios(std::string_view list) -> HiddenRatios {
        HiddenRatios out;
        while (true) {
            const auto comma = list.find(',');
            const auto token = hooks::detail::trim(list.substr(0, comma));
            if (!token.empty()) {
                const auto ratio = detail::parse_ratio(token);
                if (ratio && out.count < out.items.size()) {
                    out.items.at(out.count++) = *ratio;
                } else {
                    ++out.skipped;
                }
            }
            if (comma == std::string_view::npos) {
                break;
            }
            list.remove_prefix(comma + 1);
        }
        return out;
    }

    /// True when `w`x`h` reduces to one of `hidden`. A zero dimension is never hidden.
    inline auto is_hidden(std::uint32_t w, std::uint32_t h, const HiddenRatios &hidden) -> bool {
        if (w == 0 || h == 0) {
            return false;
        }
        const auto g  = std::gcd(w, h);
        const auto rw = w / g;
        const auto rh = h / g;
        return std::ranges::any_of(std::span(hidden.items).first(hidden.count),
                                   [&](const Ratio &r) -> bool { return r.w == rw && r.h == rh; });
    }
} // namespace games::ac::syndicate
