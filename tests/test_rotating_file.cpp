#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

#include <Windows.h>

#include <catch2/catch_test_macros.hpp>

#include "core/logging/rotating_file.hpp"
#include "core/win32/unique_handle.hpp"

#include "temp_dir.hpp"

using logging::RotatingFile;
using test::read_file;

namespace {
    // Like another process's handle that shares neither write nor delete access.
    auto exclusive_holder(const std::filesystem::path &path) -> win32::UniqueHandle<> {
        return win32::UniqueHandle<>(CreateFileW(path.c_str(),
                                                 GENERIC_READ,
                                                 FILE_SHARE_READ,
                                                 nullptr,
                                                 OPEN_EXISTING,
                                                 FILE_ATTRIBUTE_NORMAL,
                                                 nullptr));
    }
} // namespace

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
    win32::UniqueHandle<> holder(CreateFileW(path.c_str(),
                                             GENERIC_READ,
                                             FILE_SHARE_READ | FILE_SHARE_WRITE,
                                             nullptr,
                                             OPEN_EXISTING,
                                             FILE_ATTRIBUTE_NORMAL,
                                             nullptr));
    REQUIRE(holder);

    RotatingFile file(path, 1024, 2);
    file.write("current");
    file.close();
    holder.reset();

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

TEST_CASE("A log that cannot be renamed while open backs off, then is truncated past 4x its limit",
          "[logging]") {
    const test::TempDir dir(L"PatchFix rotating");
    const auto          path    = dir.path() / L"test.log";
    const auto          rotated = dir.path() / L"test.1.log";

    RotatingFile          file(path, 10, 2);
    win32::UniqueHandle<> holder(CreateFileW(path.c_str(),
                                             GENERIC_READ,
                                             FILE_SHARE_READ | FILE_SHARE_WRITE,
                                             nullptr,
                                             OPEN_EXISTING,
                                             FILE_ATTRIBUTE_NORMAL,
                                             nullptr));
    REQUIRE(holder);

    file.write("1111\n");
    file.write("2222\n");
    file.write("3333\n"); // Past 10: the rename fails, the next try waits for 20.
    file.append("crash\n");

    // Every retry first shifts test.1.log to test.2.log, so this file shows whether one ran.
    std::ofstream(rotated) << "sentinel";
    file.write("4444\n");
    CHECK(read_file(rotated) == "sentinel");

    file.write("5555\n"); // Past 20: retried and failed again, the next try waits for 30.
    CHECK_FALSE(std::filesystem::exists(rotated));
    CHECK(read_file(dir.path() / L"test.2.log") == "sentinel");

    file.write("6666\n");
    file.write("7777\n"); // Past 30: retried, the next try waits for 40.
    file.write("8888\n");
    CHECK(read_file(path) == "1111\n2222\n3333\ncrash\n4444\n5555\n6666\n7777\n8888\n");

    file.write("9999\n"); // Past 40: the rename still fails, so the file is truncated.
    file.close();
    holder.reset();

    CHECK(read_file(path) == "9999\n");
    CHECK_FALSE(std::filesystem::exists(rotated));
}

TEST_CASE("A log that cannot be renamed never grows past 4x its limit", "[logging]") {
    const test::TempDir dir(L"PatchFix rotating");
    const auto          path = dir.path() / L"test.log";

    RotatingFile          file(path, 10, 2);
    win32::UniqueHandle<> holder(CreateFileW(path.c_str(),
                                             GENERIC_READ,
                                             FILE_SHARE_READ | FILE_SHARE_WRITE,
                                             nullptr,
                                             OPEN_EXISTING,
                                             FILE_ATTRIBUTE_NORMAL,
                                             nullptr));
    REQUIRE(holder);

    // 3-byte lines do not divide the limit, so the retries fall at 12, 21, 30 and 39.
    for (int i = 0; i < 13; ++i) {
        file.write("ab\n");
    }
    CHECK(read_file(path).size() == 39);

    file.write("cd\n"); // 42 is past 40, so the file is truncated.
    file.close();
    holder.reset();

    CHECK(read_file(path) == "cd\n");
}

TEST_CASE("A log held without write or delete sharing is left alone until it is reopened",
          "[logging]") {
    const test::TempDir dir(L"PatchFix rotating");
    const auto          path = dir.path() / L"test.log";
    std::ofstream(path) << "previous";
    auto holder = exclusive_holder(path);
    REQUIRE(holder);

    RotatingFile file(path, 1024, 2);
    file.write("lost\n");
    file.append("lost\n");
    holder.reset();

    CHECK(read_file(path) == "previous");
    CHECK_FALSE(std::filesystem::exists(dir.path() / L"test.1.log"));

    file.open(path, 1024, 2);
    file.write("current");
    file.close();

    CHECK(read_file(path) == "current");
    CHECK(read_file(dir.path() / L"test.1.log") == "previous");
}

TEST_CASE("A rotated log held without write or delete sharing stays put while the current one "
          "is capped",
          "[logging]") {
    const test::TempDir dir(L"PatchFix rotating");
    const auto          path    = dir.path() / L"test.log";
    const auto          rotated = dir.path() / L"test.1.log";
    std::ofstream(rotated) << "old";
    auto holder = exclusive_holder(rotated);
    REQUIRE(holder);

    RotatingFile file(path, 10, 2);
    std::string  expected;
    for (const std::string_view line :
         {"1111\n", "2222\n", "3333\n", "4444\n", "5555\n", "6666\n", "7777\n", "8888\n"}) {
        file.write(line);
        expected += line;
    }
    CHECK(read_file(path) == expected);

    file.write("9999\n"); // Past 40: the shift still fails, so the file is truncated.
    file.close();
    holder.reset();

    CHECK(read_file(path) == "9999\n");
    CHECK(read_file(rotated) == "old");
    CHECK_FALSE(std::filesystem::exists(dir.path() / L"test.2.log"));
}
