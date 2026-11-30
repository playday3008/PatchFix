#pragma once

#include <cstdint>

#include <Windows.h>

namespace diagnostics::address_registry {
    /// Records the image range of `hModule`, read from its PE headers, for
    /// `is_plugin_address()`. Does nothing if the headers are invalid.
    void register_plugin_module(HMODULE hModule);

    /// Whether `addr` lies inside the range `register_plugin_module()` recorded. False before it
    /// runs. Lock-free, so safe inside an exception handler.
    auto is_plugin_address(std::uintptr_t addr) -> bool;
} // namespace diagnostics::address_registry
