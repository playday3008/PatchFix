#pragma once

#include <cstdint>

#include <Windows.h>

namespace diagnostics::address_registry {
    void register_plugin_module(HMODULE hModule);
    auto is_plugin_address(std::uintptr_t addr) -> bool;
} // namespace diagnostics::address_registry
