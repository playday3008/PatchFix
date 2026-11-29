#pragma once

#include <cctype>
#include <cmath>
#include <cstddef>

#include <algorithm>
#include <array>
#include <charconv>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace hooks::detail {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunsafe-buffer-usage"
    /// `std::from_chars` over a `string_view`, which need not be null-terminated.
    template<typename T>
    auto sv_from_chars(std::string_view sv, T &value) -> std::from_chars_result {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic)
        return std::from_chars(sv.data(), sv.data() + sv.size(), value);
    }

    /// True when `from_chars` consumed the whole view, not just a valid prefix.
    inline auto consumed_all(std::string_view sv, const char *end) -> bool {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic)
        return end == sv.data() + sv.size();
    }
#pragma clang diagnostic pop

    /// `sv` without leading and trailing characters that `std::isspace` accepts.
    inline auto trim(std::string_view sv) -> std::string_view {
        const auto is_space = [](char c) -> bool {
            return std::isspace(static_cast<unsigned char>(c)) != 0;
        };
        while (!sv.empty() && is_space(sv.front())) {
            sv.remove_prefix(1);
        }
        while (!sv.empty() && is_space(sv.back())) {
            sv.remove_suffix(1);
        }
        return sv;
    }

    /// Parses a float, or `std::nullopt` unless the whole trimmed string is a finite number.
    ///
    /// `from_chars` reports success on a partial parse and happily yields nan/inf, both of which
    /// propagate into the camera and the frame pacer.
    inline auto parse_finite(std::string_view sv) -> std::optional<float> {
        sv = trim(sv);
        if (sv.empty()) {
            return std::nullopt;
        }
        float val      = 0.0F;
        auto [ptr, ec] = sv_from_chars(sv, val);
        if (ec != std::errc {} || !consumed_all(sv, ptr) || !std::isfinite(val)) {
            return std::nullopt;
        }
        return val;
    }

    /// Case-insensitive equality via `std::tolower`; views of different lengths never match.
    inline auto ascii_iequal(std::string_view a, std::string_view b) -> bool {
        return std::ranges::equal(a, b, [](char x, char y) -> bool {
            return std::tolower(static_cast<unsigned char>(x)) ==
                   std::tolower(static_cast<unsigned char>(y));
        });
    }

    /// Matches `s` against the names in `table` case-insensitively, then as an integer. Names must
    /// match exactly apart from case, while the integer may have surrounding whitespace. Anything
    /// unmatched yields `fallback`, as does an integer outside `[0, _count)` when `E` has an
    /// `_count` enumerator.
    template<typename E, std::size_t N>
    auto parse_enum(const std::string                                   &s,
                    const std::array<std::pair<std::string_view, E>, N> &table,
                    E                                                    fallback) -> E {
        for (const auto &[name, val] : table) {
            if (ascii_iequal(s, name)) {
                return val;
            }
        }
        const std::string_view num = trim(s);
        int                    raw = 0;
        auto [ptr, ec]             = sv_from_chars(num, raw);
        if (ec == std::errc {} && consumed_all(num, ptr)) {
            if constexpr (requires { E::_count; }) {
                if (raw < 0 || raw >= static_cast<int>(std::to_underlying(E::_count))) {
                    return fallback;
                }
            }
            return static_cast<E>(raw);
        }
        return fallback;
    }
} // namespace hooks::detail

namespace hooks {
    /// The `ini_field` parser used when none is given. It has no primary definition, so a config
    /// field of a type without a specialization fails to compile. Specialize it for each other type
    /// a config stores, typically enums via `detail::parse_enum`.
    template<typename T>
    struct default_parser;

    /// Malformed or non-finite input yields `0.0F`, not the field's default.
    template<>
    struct default_parser<float> {
        /// Surrounding whitespace is ignored; trailing garbage makes the whole value malformed.
        [[maybe_unused]] static auto operator()(const std::string &s) -> float {
            return detail::parse_finite(s).value_or(0.0F);
        }
    };

    /// Accepts `true`/`yes`/`on` and `false`/`no`/`off` in any case; anything else is true only
    /// when it starts with a nonzero integer.
    template<>
    struct default_parser<bool> {
        /// Nothing is trimmed, so a keyword with any surrounding whitespace, or a number with
        /// leading whitespace, yields false.
        [[maybe_unused]] static auto operator()(const std::string &s) -> bool {
            constexpr auto truthy = std::to_array<std::string_view>({
                "true",
                "yes",
                "on",
            });
            constexpr auto falsy  = std::to_array<std::string_view>({
                "false",
                "no",
                "off",
            });

            if (std::ranges::any_of(truthy, [&](std::string_view t) -> bool {
                    return detail::ascii_iequal(s, t);
                })) {
                return true;
            }
            if (std::ranges::any_of(falsy, [&](std::string_view f) -> bool {
                    return detail::ascii_iequal(s, f);
                })) {
                return false;
            }
            int val = 0;
            detail::sv_from_chars(s, val);
            return val != 0;
        }
    };

    /// Parses an aspect ratio given as `W:H` or as a plain number. Empty, `0`, malformed input and
    /// a non-positive height all yield `0.0F`; callers treat any result of 0 or less as unset.
    struct ratio_parser {
        /// Returns `W / H` or the plain number; a negative result is returned as is, not clamped.
        [[maybe_unused]] static auto operator()(const std::string &s) -> float {
            const std::string_view str(s);
            if (str.empty() || str == "0") {
                return 0.0F;
            }
            auto colon = str.find(':');
            if (colon != std::string_view::npos) {
                const auto w = detail::parse_finite(str.substr(0, colon));
                const auto h = detail::parse_finite(str.substr(colon + 1));
                if (!w || !h || *h <= 0.0F) {
                    return 0.0F;
                }
                return *w / *h;
            }
            return detail::parse_finite(str).value_or(0.0F);
        }
    };

    /// A float clamped to `[0, 1]`; malformed input yields `0.0F`.
    struct clamped_unit_parser {
        /// Non-finite input such as `inf` is malformed and yields `0.0F`, not `1.0F`.
        [[maybe_unused]] static auto operator()(const std::string &s) -> float {
            return std::clamp(default_parser<float> {}(s), 0.0F, 1.0F);
        }
    };
} // namespace hooks
