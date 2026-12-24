#include <stop_token>

#include <Windows.h>

#include "games/entry.hpp"
#include "games/run.hpp"

#include "games/nfs/rivals/registry.hpp"

namespace games {
    void init(HMODULE hModule, const std::stop_token &stop) {
        games::run<games::nfs::Rivals>(hModule, stop, games::nfs::rivals::registry());
    }
} // namespace games
