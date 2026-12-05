#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include <Windows.h>

#include <catch2/catch_test_macros.hpp>

#include "core/logging/rotating_file.hpp"

#include "temp_dir.hpp"

using logging::RotatingFile;

namespace {
    auto read_file(const std::filesystem::path &path) -> std::string {
        std::ifstream in(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    }
} // namespace

TEST_CASE("Rotated files are named like spdlog names them", "[logging]") {
    const std::filesystem::path log {L"dir/PatchFix.log"};
    CHECK(RotatingFile::rotated_name(log, 0) == log);
    CHECK(RotatingFile::rotated_name(log, 2) == std::filesystem::path {L"dir/PatchFix.2.log"});
    CHECK(RotatingFile::rotated_name(L"dir/log", 1) == std::filesystem::path {L"dir/log.1"});
}

TEST_CASE("Opening a non-empty log rotates it", "[logging]") {
    const test::TempDir dir(L"PatchFix rotating");
    const auto          path = dir.path() / L"test.log";
    std::ofstream(path) << "previous";

    RotatingFile file(path, 1024, 2);
    file.write("current");
    file.close();

    CHECK(read_file(path) == "current");
    CHECK(read_file(dir.path() / L"test.1.log") == "previous");
}

TEST_CASE("Writing past the size limit rotates and keeps max_files old logs", "[logging]") {
    const test::TempDir dir(L"PatchFix rotating");
    const auto          path = dir.path() / L"test.log";

    RotatingFile file(path, 10, 2);
    for (const auto *line : {"aaaaaaaa\n", "bbbbbbbb\n", "cccccccc\n", "dddddddd\n"}) {
        file.write(line);
    }
    file.close();

    CHECK(read_file(path) == "dddddddd\n");
    CHECK(read_file(dir.path() / L"test.1.log") == "cccccccc\n");
    CHECK(read_file(dir.path() / L"test.2.log") == "bbbbbbbb\n");
    CHECK_FALSE(std::filesystem::exists(dir.path() / L"test.3.log"));
}

TEST_CASE("With no rotated files kept, the log is truncated in place", "[logging]") {
    const test::TempDir dir(L"PatchFix rotating");
    const auto          path = dir.path() / L"test.log";

    RotatingFile file(path, 10, 0);
    file.write("aaaaaaaa\n");
    file.write("bbbbbbbb\n");
    file.close();

    CHECK(read_file(path) == "bbbbbbbb\n");
    CHECK_FALSE(std::filesystem::exists(dir.path() / L"test.1.log"));
}

TEST_CASE("A log that cannot be renamed is truncated instead", "[logging]") {
    const test::TempDir dir(L"PatchFix rotating");
    const auto          path = dir.path() / L"test.log";
    std::ofstream(path) << "previous";

    // Like a previous process's handle that does not share delete access.
    auto *const holder = CreateFileW(path.c_str(),
                                     GENERIC_READ,
                                     FILE_SHARE_READ | FILE_SHARE_WRITE,
                                     nullptr,
                                     OPEN_EXISTING,
                                     FILE_ATTRIBUTE_NORMAL,
                                     nullptr);
    REQUIRE(holder != INVALID_HANDLE_VALUE);

    RotatingFile file(path, 1024, 2);
    file.write("current");
    file.close();
    CloseHandle(holder);

    CHECK(read_file(path) == "current");
    CHECK_FALSE(std::filesystem::exists(dir.path() / L"test.1.log"));
}

TEST_CASE("append writes to the current file after a rotation", "[logging]") {
    const test::TempDir dir(L"PatchFix rotating");
    const auto          path = dir.path() / L"test.log";

    RotatingFile file(path, 10, 1);
    file.write("aaaaaaaa\n");
    file.append("crash 1\n");
    file.write("bbbbbbbb\n");
    file.append("crash 2\n");
    file.close();

    CHECK(read_file(dir.path() / L"test.1.log") == "aaaaaaaa\ncrash 1\n");
    CHECK(read_file(path) == "bbbbbbbb\ncrash 2\n");
}

TEST_CASE("A closed log ignores writes and appends, even past its size limit", "[logging]") {
    const test::TempDir dir(L"PatchFix rotating");
    const auto          path = dir.path() / L"test.log";

    RotatingFile file(path, 10, 1);
    file.write("open\n");
    file.close();
    file.write("written past the limit\n");
    file.append("appended\n");

    CHECK(read_file(path) == "open\n");
    CHECK_FALSE(std::filesystem::exists(dir.path() / L"test.1.log"));
}
