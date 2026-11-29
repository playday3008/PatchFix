#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include <Windows.h>

namespace win32::module {
    auto path(HMODULE hModule) -> std::filesystem::path;
    auto file_name(HMODULE hModule) -> std::string;

    struct VersionInfo {
        // NOLINTBEGIN(misc-non-private-member-variables-in-classes)
        std::string internal_name;
        std::string product_version;
        // NOLINTEND(misc-non-private-member-variables-in-classes)
    };

    /// `InternalName` and `ProductVersion` from the module's version resource,
    /// in its first listed language. nullopt if the module has none.
    auto version_info(HMODULE hModule) -> std::optional<VersionInfo>;
} // namespace win32::module
