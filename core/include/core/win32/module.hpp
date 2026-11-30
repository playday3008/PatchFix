#pragma once

#include <filesystem>
#include <optional>
#include <string>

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
} // namespace win32::module
