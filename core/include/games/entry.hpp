#pragma once

#include <stop_token>

#include <Windows.h>

namespace games {
    /// Defined once per plugin by the game's own sources. Runs on the init thread `DllMain`
    /// spawns; `stop` is requested on detach.
    void init(HMODULE hModule, const std::stop_token &stop);
} // namespace games
