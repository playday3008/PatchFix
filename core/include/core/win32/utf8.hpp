#pragma once

#include <cstddef>

#include <filesystem>
#include <span>
#include <string>
#include <string_view>

#include <Windows.h>

namespace win32::utf8 {
    /// Upper bound on UTF-8 bytes per UTF-16 code unit: a BMP unit takes at most 3, a surrogate
    /// pair 4 for two units, and an unpaired surrogate becomes U+FFFD (3 bytes).
    inline constexpr std::size_t k_max_bytes_per_unit = 3;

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

    /// Converts `src` to UTF-8. Returns an empty string for empty input or on failure.
    inline auto from_wide(std::wstring_view src) -> std::string {
        std::string result;
        result.resize_and_overwrite(src.size() * k_max_bytes_per_unit,
                                    [src](char *buf, std::size_t size) -> std::size_t {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunsafe-buffer-usage-in-container"
                                        return from_wide(src, std::span<char> {buf, size}).size();
#pragma clang diagnostic pop
                                    });
        return result;
    }

    /// Converts `path` from its native UTF-16 form to UTF-8. Returns an empty string for an empty
    /// path or on failure.
    inline auto from_path(const std::filesystem::path &path) -> std::string {
        return from_wide(path.native());
    }
} // namespace win32::utf8
