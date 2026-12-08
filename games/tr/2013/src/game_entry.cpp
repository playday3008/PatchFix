#include <stop_token>

#include <Windows.h>

#include "games/entry.hpp"
#include "games/run.hpp"

#include "games/tr/2013/registry.hpp"

namespace games {
    void init(HMODULE hModule, const std::stop_token &stop) {
        games::run<games::tr::TR2013>(hModule, stop, games::tr::tr2013::registry());
    }
} // namespace games
