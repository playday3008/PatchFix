#include <stop_token>

#include <Windows.h>

#include "games/entry.hpp"
#include "games/run.hpp"

#include "games/ac/syndicate/registry.hpp"

namespace games {
    void init(HMODULE hModule, const std::stop_token &stop) {
        games::run<games::ac::Syndicate>(hModule, stop, games::ac::syndicate::registry());
    }
} // namespace games
