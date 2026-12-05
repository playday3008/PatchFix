#pragma once

#include <cstddef>

#include <filesystem>
#include <span>
#include <string>
#include <string_view>

#include <Windows.h>

namespace win32::utf8 {
    /// Converts `src_len` UTF-16 code units at `src` to UTF-8. Passing -1 converts up to and
    /// including the null terminator, which then ends up in the result. Returns an empty string on
    /// failure.
    inline auto from_wide(LPCWCH src, int src_len) -> std::string {
        const int len = WideCharToMultiByte(CP_UTF8, 0, src, src_len, nullptr, 0, nullptr, nullptr);
        if (len <= 0) {
            return {};
        }
        std::string result(static_cast<std::size_t>(len), '\0');
        WideCharToMultiByte(CP_UTF8, 0, src, src_len, result.data(), len, nullptr, nullptr);
        return result;
    }

    /// Converts `src` to UTF-8 in `out` without allocating, for crash handlers. Returns the written
    /// prefix of `out`, or an empty view when `src` is empty, does not fit `out`, or fails to
    /// convert; `out` may then hold part of the text.
    inline auto from_wide(std::wstring_view src, std::span<char> out) -> std::string_view {
        if (src.empty() || out.empty()) {
            return {};
        }
        const int len = WideCharToMultiByte(CP_UTF8,
                                            0,
                                            src.data(),
                                            static_cast<int>(src.size()),
                                            out.data(),
                                            static_cast<int>(out.size()),
                                            nullptr,
                                            nullptr);
        return {out.data(), static_cast<std::size_t>(len > 0 ? len : 0)};
    }

    /// Converts `path` from its native UTF-16 form to UTF-8, without a terminator. Returns an empty
    /// string for an empty path or on failure.
    inline auto from_path(const std::filesystem::path &path) -> std::string {
        const auto &wide = path.native();
        return from_wide(wide.c_str(), static_cast<int>(wide.size()));
    }
} // namespace win32::utf8
