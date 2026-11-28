#pragma once

#include <filesystem>
#include <string>

#include <Windows.h>

namespace win32::module {
    auto path(HMODULE hModule) -> std::filesystem::path;
    auto file_name(HMODULE hModule) -> std::string;
} // namespace win32::module
