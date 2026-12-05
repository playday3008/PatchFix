#include "core/win32/module.hpp"

#include <cstddef>
#include <cstdint>

#include <array>
#include <filesystem>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <Windows.h>

#include "core/win32/utf8.hpp"

namespace win32::module {
    auto path(HMODULE hModule) -> std::filesystem::path {
        // Paths can exceed MAX_PATH where long paths are enabled. A result that
        // fills the buffer may be truncated, so grow until it does not.
        constexpr DWORD k_max_len = 32768;
        std::wstring    buf(MAX_PATH, L'\0');
        while (true) {
            const DWORD len =
                GetModuleFileNameW(hModule, buf.data(), static_cast<DWORD>(buf.size()));
            if (len == 0) {
                return {};
            }
            if (len < buf.size()) {
                buf.resize(len);
                return {std::move(buf)};
            }
            if (buf.size() >= k_max_len) {
                return {};
            }
            buf.resize(buf.size() * 2);
        }
    }

    auto base_name(HMODULE hModule, std::span<char> out) -> std::string_view {
        constexpr DWORD                  k_path_size = 1024;
        std::array<wchar_t, k_path_size> full {};
        const DWORD len = GetModuleFileNameW(hModule, full.data(), k_path_size);
        // A result that fills the buffer may be cut off, and then so is its last component.
        if (len == 0 || len >= k_path_size) {
            return {};
        }
        const std::wstring_view path_view {full.data(), len};
        return utf8::from_wide(path_view.substr(path_view.find_last_of(L"\\/") + 1), out);
    }

    auto version_info(HMODULE hModule) -> std::optional<VersionInfo> {
        const auto file = path(hModule);
        if (file.empty()) {
            return std::nullopt;
        }
        // VerQueryValueW is only documented to work on a block that
        // GetFileVersionInfoW filled, so read the resource through the file.
        DWORD      ignored = 0;
        const auto size    = GetFileVersionInfoSizeW(file.c_str(), &ignored);
        if (size == 0) {
            return std::nullopt;
        }
        std::vector<std::byte> block(size);
        if (GetFileVersionInfoW(file.c_str(), 0, size, block.data()) == FALSE) {
            return std::nullopt;
        }

        struct Translation {
            std::uint16_t language;
            std::uint16_t code_page;
        };
        void *translations = nullptr;
        UINT  len          = 0;
        if (VerQueryValueW(block.data(), L"\\VarFileInfo\\Translation", &translations, &len) ==
                FALSE ||
            len < sizeof(Translation)) {
            return std::nullopt;
        }
        const auto *first = static_cast<const Translation *>(translations);

        auto query = [&](const wchar_t *name) -> std::string {
            const auto key       = std::format(L"\\StringFileInfo\\{:04x}{:04x}\\{}",
                                               first->language,
                                               first->code_page,
                                               name);
            void      *value     = nullptr;
            UINT       value_len = 0;
            if (VerQueryValueW(block.data(), key.c_str(), &value, &value_len) == FALSE ||
                value_len == 0) {
                return {};
            }
            // value_len counts the terminating null.
            return utf8::from_wide(static_cast<const wchar_t *>(value),
                                   static_cast<int>(value_len - 1));
        };

        return VersionInfo {
            .internal_name   = query(L"InternalName"),
            .product_version = query(L"ProductVersion"),
        };
    }
} // namespace win32::module
