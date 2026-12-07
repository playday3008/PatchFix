#include <cstdint>

#include <Windows.h>

#include <catch2/catch_test_macros.hpp>

#include "core/logger.hpp"

#include "core/diagnostics/crash_handler.hpp"

#include "temp_dir.hpp"

namespace {
    // Calls an address no module maps and handles the fault, so the VEH sees a first-chance
    // fault whose module lookup fails.
    void call_unmapped() {
        const auto target = reinterpret_cast<void (*)()>(std::uintptr_t {0x1234});
        __try {
            target();
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
} // namespace

TEST_CASE("The VEH leaves the thread's last error as it found it", "[crash_handler]") {
    const test::TempDir dir(L"PatchFix crash handler");
    const auto          path = dir.path() / L"crash.log";
    logger::init(path);
    diagnostics::crash_handler::install();

    SetLastError(0xDEADC0DE);
    call_unmapped();
    const auto error = GetLastError();

    diagnostics::crash_handler::uninstall();
    const auto text = test::read_file(path);
    logger::shutdown();

    CHECK(text.contains("] [crash] [critical] VEH: ACCESS_VIOLATION (0xC0000005) at 0x"));
    CHECK(error == 0xDEADC0DE);
}
