#pragma once

#include <stop_token>
#include <string_view>

#include <Windows.h>

namespace vmp::integrity_bypass {
    [[nodiscard]] auto install(HMODULE game_module, std::string_view vmp_section_prefix) -> bool;

    [[nodiscard]] auto active() -> bool;

    void wait_for_unpack(const std::stop_token &stop);

    void wait_for_integrity_thread(const std::stop_token &stop);

    void uninstall();
} // namespace vmp::integrity_bypass
