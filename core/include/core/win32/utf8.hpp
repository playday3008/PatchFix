#pragma once

#include <cstddef>

#include <filesystem>
#include <string>

#include <Windows.h>

namespace win32::utf8 {
    inline auto from_wide(LPCWCH src, int src_len) -> std::string {
        const int len = WideCharToMultiByte(CP_UTF8, 0, src, src_len, nullptr, 0, nullptr, nullptr);
        if (len <= 0) {
            return {};
        }
        std::string result(static_cast<std::size_t>(len), '\0');
        WideCharToMultiByte(CP_UTF8, 0, src, src_len, result.data(), len, nullptr, nullptr);
        return result;
    }

    inline auto from_path(const std::filesystem::path &path) -> std::string {
        const auto &wide = path.native();
        return from_wide(wide.c_str(), static_cast<int>(wide.size()));
    }
} // namespace win32::utf8
