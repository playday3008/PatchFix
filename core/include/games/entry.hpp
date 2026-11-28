#pragma once

#include <stop_token>

#include <Windows.h>

namespace games {
    /// Defined once per plugin by the game's own sources.
    void init(HMODULE hModule, const std::stop_token &stop);
} // namespace games
