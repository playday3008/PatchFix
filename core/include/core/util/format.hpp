#pragma once

#include <cstddef>

#include <format>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>

namespace util::detail {
    template<typename CharT, typename... Args>
    auto format_into(std::span<CharT>                                               out,
                     std::basic_format_string<CharT, std::type_identity_t<Args>...> fmt,
                     Args &&...args) -> std::basic_string_view<CharT> {
        const auto result = std::format_to_n(out.data(),
                                             static_cast<std::ptrdiff_t>(out.size()),
                                             fmt,
                                             std::forward<Args>(args)...);
        return {out.data(), result.out};
    }
} // namespace util::detail

namespace util {
    /// Formats into `out` and returns the written prefix, cut at the end of `out` if the text is
    /// longer, so a result as long as `out` may have been cut. Allocates nothing itself; heap-free
    /// as long as the argument formatters are (integers, strings and views are).
    template<typename... Args>
    [[nodiscard]] auto
        format_into(std::span<char> out, std::format_string<Args...> fmt, Args &&...args)
            -> std::string_view {
        return detail::format_into<char, Args...>(out, fmt, std::forward<Args>(args)...);
    }

    /// Wide-character form of `format_into()`.
    template<typename... Args>
    [[nodiscard]] auto
        format_into(std::span<wchar_t> out, std::wformat_string<Args...> fmt, Args &&...args)
            -> std::wstring_view {
        return detail::format_into<wchar_t, Args...>(out, fmt, std::forward<Args>(args)...);
    }
} // namespace util
