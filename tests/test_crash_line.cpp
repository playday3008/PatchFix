#include <algorithm>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "core/logger.hpp"

#include "temp_dir.hpp"

namespace {
    auto mask_digits(std::string text) -> std::string {
        std::ranges::replace_if(text, [](char c) -> bool { return c >= '0' && c <= '9'; }, '0');
        return text;
    }
} // namespace

TEST_CASE("Crash lines land between spdlog lines in the order they were written", "[logger]") {
    const test::TempDir dir(L"PatchFix crash line");
    const auto          path = dir.path() / L"crash.log";
    logger::init(path);
    logger::get("test")->info("before");
    logger::crash().critical("VEH: {} line", "raw");
    logger::get("test")->info("after");
    logger::crash().warn("VEH: warned");

    const auto text = test::read_file(path);
    logger::shutdown();

    const auto raw = text.find("] [crash] [critical] VEH: raw line\r\n");
    REQUIRE(raw != std::string::npos);
    CHECK(text.find("] [test] [info] before") < raw);
    CHECK(text.find("] [test] [info] after") > raw);
    CHECK(text.contains("] [crash] [warning] VEH: warned\r\n"));
}

TEST_CASE("A crash line is laid out like the spdlog line of the same name and level", "[logger]") {
    const test::TempDir dir(L"PatchFix crash line");
    const auto          path = dir.path() / L"crash.log";
    logger::init(path);
    logger::get("crash")->critical("layout probe");
    logger::crash().critical("layout probe");

    const auto text = test::read_file(path);
    logger::shutdown();

    const auto eol = text.find("\r\n");
    REQUIRE(eol != std::string::npos);
    CHECK(mask_digits(text.substr(0, eol + 2)) == mask_digits(text.substr(eol + 2)));
}

TEST_CASE("A crash line longer than the buffer is cut and still ends the line", "[logger]") {
    const test::TempDir dir(L"PatchFix crash line");
    const auto          path = dir.path() / L"crash.log";
    logger::init(path);
    logger::crash().critical("{}", std::string(2000, 'x'));
    logger::get("test")->info("next");

    const auto text = test::read_file(path);
    logger::shutdown();

    const auto eol = text.find("\r\n");
    REQUIRE(eol != std::string::npos);
    CHECK(eol == 510);
    CHECK(text.substr(eol + 2).contains("] [test] [info] next"));
}

TEST_CASE("Crash line follows the log file across rotation", "[logger]") {
    const test::TempDir dir(L"PatchFix crash line");
    const auto          path = dir.path() / L"crash.log";
    logger::init(path, 256, 1);
    for (int i = 0; i < 8; ++i) {
        logger::get("test")->info("filler line {} to push the file past its size limit", i);
    }
    logger::crash().critical("VEH: after rotation");

    const auto current = test::read_file(path);
    const auto rotated = test::read_file(dir.path() / L"crash.1.log");
    logger::shutdown();

    REQUIRE(rotated.contains("filler"));
    CHECK(current.contains("VEH: after rotation"));
    CHECK_FALSE(rotated.contains("VEH: after rotation"));
}

TEST_CASE("Crash lines follow the logger through shutdown and a second init", "[logger]") {
    const test::TempDir dir(L"PatchFix crash line");
    const auto          path = dir.path() / L"crash.log";
    logger::init(path);
    logger::crash().critical("VEH: first run");
    logger::shutdown();
    logger::crash().critical("VEH: too late");
    logger::init(path);
    logger::crash().critical("VEH: second run");

    const auto current = test::read_file(path);
    const auto rotated = test::read_file(dir.path() / L"crash.1.log");
    logger::shutdown();
    logger::crash().critical("VEH: too late");

    CHECK(rotated.contains("] [crash] [critical] VEH: first run\r\n"));
    CHECK(current.contains("] [crash] [critical] VEH: second run\r\n"));
    CHECK_FALSE(current.contains("VEH: first run"));
    CHECK_FALSE(rotated.contains("VEH: too late"));
    CHECK_FALSE(test::read_file(path).contains("VEH: too late"));
}

static_assert(logger::detail::extract_logger_name("/src/core/hooks/fov_scale.cpp") ==
              "hooks/fov_scale");
static_assert(logger::detail::extract_logger_name(R"(C:\src\hooks\fov_scale.cpp)") ==
              R"(hooks\fov_scale)");
static_assert(logger::detail::extract_logger_name(R"(C:\src/hooks\fov_scale.cpp)") ==
              R"(hooks\fov_scale)");
static_assert(logger::detail::extract_logger_name("hooks/fov_scale.cpp") == "hooks/fov_scale");
static_assert(logger::detail::extract_logger_name("fov_scale.cpp") == "fov_scale");
static_assert(logger::detail::extract_logger_name("/fov_scale.cpp") == "fov_scale");
static_assert(logger::detail::extract_logger_name("src/game.v2/Makefile") == "game.v2/Makefile");
static_assert(logger::detail::extract_logger_name("src/hooks/archive.tar.gz") ==
              "hooks/archive.tar");
