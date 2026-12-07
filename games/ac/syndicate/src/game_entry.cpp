#include <stop_token>

#include <Windows.h>

#include "core/logger.hpp"

#include "core/diagnostics/crash_report.hpp"

#include "games/entry.hpp"
#include "games/run.hpp"

#include "games/ac/syndicate/registry.hpp"

namespace games {
    void init(HMODULE hModule, const std::stop_token &stop) {
        __try {
            games::run<games::ac::Syndicate>(hModule, stop, games::ac::syndicate::registry());
        } __except (diagnostics::fault_filter(GetExceptionInformation(), "games::init")) {
            logger::crash().critical("Fatal exception during init: plugin disabled");
        }
    }
} // namespace games
