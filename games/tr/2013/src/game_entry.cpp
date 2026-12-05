#include <stop_token>

#include <Windows.h>

#include "core/logger.hpp"

#include "core/diagnostics/crash_report.hpp"

#include "games/entry.hpp"
#include "games/run.hpp"

#include "games/tr/2013/registry.hpp"

namespace games {
    void init(HMODULE hModule, const std::stop_token &stop) {
        __try {
            games::run<games::tr::TR2013>(hModule, stop, games::tr::tr2013::registry());
        } __except (diagnostics::fault_filter(GetExceptionInformation(), "games::init")) {
            logger::crash().critical("Fatal exception during init: plugin disabled");
        }
    }
} // namespace games
