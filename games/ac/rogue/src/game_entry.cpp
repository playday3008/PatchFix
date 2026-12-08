#include <stop_token>

#include <Windows.h>

#include "games/entry.hpp"
#include "games/run.hpp"

#include "games/ac/rogue/registry.hpp"

namespace games {
    void init(HMODULE hModule, const std::stop_token &stop) {
        games::run<games::ac::Rogue>(hModule, stop, games::ac::rogue::registry());
    }
} // namespace games
