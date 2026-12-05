#include <filesystem>
#include <format>
#include <regex>
#include <string>
#include <vector>

#include <Windows.h>

#include <catch2/catch_test_macros.hpp>

#include "core/logger.hpp"

#include "core/diagnostics/minidump.hpp"
#include "core/win32/utf8.hpp"

#include "temp_dir.hpp"

// init() publishes process-wide state with no way back. The prefix lies in a temporary directory,
// so once the test ends any later dump in this process fails to create instead of landing
// somewhere else.
TEST_CASE("Back-to-back dumps follow the prefix and never overwrite", "[minidump]") {
    const test::TempDir dir(L"PatchFix minidump");
    const auto          log_path = dir.path() / L"crash.log";
    logger::init(log_path);
    diagnostics::minidump::init(dir.path() / L"Плагин");

    CONTEXT ctx {};
    RtlCaptureContext(&ctx);
    EXCEPTION_RECORD rec {};
    rec.ExceptionCode = EXCEPTION_INT_DIVIDE_BY_ZERO;
    EXCEPTION_POINTERS ep {.ExceptionRecord = &rec, .ContextRecord = &ctx};
    diagnostics::minidump::write(&ep);
    diagnostics::minidump::write(&ep);

    const auto text = test::read_file(log_path);
    logger::shutdown();

    std::vector<std::string> dumps;
    for (const auto &entry : std::filesystem::directory_iterator(dir.path())) {
        if (entry.path().extension() == L".dmp") {
            dumps.push_back(win32::utf8::from_path(entry.path().filename()));
            CHECK(entry.file_size() > 0);
        }
    }

    const std::regex name(
        std::format(R"(Плагин\.\d{{8}}_\d{{6}}\.\d{{3}}_{}\.dmp)", GetCurrentThreadId()));
    for (const auto &dump : dumps) {
        CHECK(std::regex_match(dump, name));
        CHECK(text.contains(std::format("] [crash] [critical] Minidump written: {}\r\n", dump)));
    }

    // GetLocalTime advances once per clock tick, so both calls can build the same name. The second
    // CREATE_NEW must then be refused with ERROR_FILE_EXISTS rather than overwrite the first dump.
    if (dumps.size() == 1) {
        CHECK(text.find("Minidump written: ") == text.rfind("Minidump written: "));
        CHECK(text.contains(
            std::format("] [crash] [warning] Minidump: failed to create {} (error {})\r\n",
                        dumps[0],
                        ERROR_FILE_EXISTS)));
    } else {
        REQUIRE(dumps.size() == 2);
    }
}

TEST_CASE("A dump without an exception is written for a hang", "[minidump]") {
    const test::TempDir dir(L"PatchFix hang dump");
    const auto          log_path = dir.path() / L"crash.log";
    logger::init(log_path);
    diagnostics::minidump::init(dir.path() / L"Hang");

    diagnostics::minidump::write(nullptr);

    const auto text = test::read_file(log_path);
    logger::shutdown();

    int dumps = 0;
    for (const auto &entry : std::filesystem::directory_iterator(dir.path())) {
        if (entry.path().extension() == L".dmp") {
            ++dumps;
            CHECK(entry.file_size() > 0);
        }
    }
    CHECK(dumps == 1);
    CHECK(text.contains("Minidump written: Hang."));
}
