#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <type_traits>

#include <Windows.h>

namespace win32::module {
    /// Full path of `hModule`, with no `MAX_PATH` limit. `nullptr` names the process
    /// executable. Returns an empty path on failure.
    auto path(HMODULE hModule) -> std::filesystem::path;
    /// File name of `path(hModule)` as UTF-8, or an empty string on failure.
    auto file_name(HMODULE hModule) -> std::string;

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
