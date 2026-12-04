#include <stop_token>

#include <Windows.h>

#include "core/logger.hpp"

#include "core/diagnostics/crash_report.hpp"

#include "games/entry.hpp"
#include "games/run.hpp"

#include "games/ac/rogue/registry.hpp"

namespace games {
    void init(HMODULE hModule, const std::stop_token &stop) {
        __try {
            games::run<games::ac::Rogue>(hModule, stop, games::ac::rogue::registry());
        } __except (diagnostics::fault_filter(GetExceptionInformation(), "games::init")) {
            logger::get()->critical("Fatal exception during init — plugin disabled");
        }
    }
} // namespace games
