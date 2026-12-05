#pragma once

#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>

#include <Windows.h>

namespace win32::module {
    /// Full path of `hModule` written into `out`, without allocating, so crash handlers can use it
    /// on a corrupt heap. `nullptr` names the process executable. Returns the written prefix of
    /// `out`, followed by a terminator inside `out`, or an empty view when the lookup fails or the
    /// path does not fit; `out` may then hold part of the path.
    auto path(HMODULE hModule, std::span<wchar_t> out) -> std::wstring_view;

    /// Full path of `hModule`, with no `MAX_PATH` limit. `nullptr` names the process
    /// executable. Returns an empty path on failure.
    auto path(HMODULE hModule) -> std::filesystem::path;

    /// File name of `hModule` as UTF-8 in `out`, without allocating, so crash handlers can use it
    /// on a corrupt heap. Returns the written prefix of `out`, or an empty view when the module's
    /// full path does not fit an internal stack buffer, the name does not fit `out`, or the lookup
    /// fails; `out` may then hold part of the name.
    auto base_name(HMODULE hModule, std::span<char> out) -> std::string_view;

    /// Strings read from a module's version resource by `version_info()`.
    struct VersionInfo {
        // NOLINTBEGIN(misc-non-private-member-variables-in-classes)
        std::string internal_name;   ///< `InternalName` as UTF-8, empty if absent.
        std::string product_version; ///< `ProductVersion` as UTF-8, empty if absent.
        // NOLINTEND(misc-non-private-member-variables-in-classes)
    };

    /// `InternalName` and `ProductVersion` from the module's version resource, in its first listed
    /// language. `std::nullopt` if the module has no version resource or translation table, or
    /// its path cannot be read; a string missing from the resource comes back empty. Reads the
    /// module's file on disk, not the mapped image.
    auto version_info(HMODULE hModule) -> std::optional<VersionInfo>;

    /// Export `name` of `hModule` as the function type `Fn`, or null if it is missing. The caller
    /// vouches that `Fn` matches the export: `GetProcAddress` returns an untyped `FARPROC`.
    template<typename Fn>
        requires std::is_function_v<Fn>
    auto proc(HMODULE hModule, const char *name) -> Fn * {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wcast-function-type-strict"
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
        return reinterpret_cast<Fn *>(GetProcAddress(hModule, name));
#pragma clang diagnostic pop
    }
} // namespace win32::module
