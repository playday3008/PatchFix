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

#include "core/mem/lifetime.hpp"
#include "core/win32/utf8.hpp"

namespace win32::module {
    namespace {
        // The loader keeps module paths in a UNICODE_STRING, whose USHORT byte count caps them at
        // 32767 units; one more holds the terminator.
        constexpr std::size_t k_max_path_len = 32768;
        // Stack budget for the full path base_name() splits. It runs inside crash handlers.
        constexpr std::size_t k_name_lookup_len = 1024;
    } // namespace

    auto path(HMODULE hModule, std::span<wchar_t> out) -> std::wstring_view {
        const DWORD len = GetModuleFileNameW(hModule, out.data(), static_cast<DWORD>(out.size()));
        // A result that fills the buffer may be cut off.
        if (len == 0 || len >= out.size()) {
            return {};
        }
        return {out.data(), len};
    }

    auto path(HMODULE hModule) -> std::filesystem::path {
        std::wstring buf(k_max_path_len, L'\0');
        buf.resize(path(hModule, buf).size());
        return {std::move(buf)};
    }

    auto base_name(HMODULE hModule, std::span<char> out) -> std::string_view {
        std::array<wchar_t, k_name_lookup_len> buf {};
        const auto                             full = path(hModule, buf);
        // An empty path yields an empty name: npos + 1 is 0 and from_wide rejects empty input.
        return utf8::from_wide(full.substr(full.find_last_of(L"\\/") + 1), out);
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
        const auto *first = mem::start_lifetime_as<const Translation>(translations);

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
            const auto text = mem::start_lifetime_as_array<wchar_t>(value, value_len - 1);
            return utf8::from_wide(std::wstring_view {text.data(), text.size()});
        };

        return VersionInfo {
            .internal_name   = query(L"InternalName"),
            .product_version = query(L"ProductVersion"),
        };
    }
} // namespace win32::module
