#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "core/logger.hpp"

namespace {
    auto read_file(const std::filesystem::path &path) -> std::string {
        std::ifstream in(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    }

    auto log_path(const char *name) -> std::filesystem::path {
        return std::filesystem::temp_directory_path() / name;
    }
} // namespace

TEST_CASE("Crash lines land between spdlog lines in the order they were written", "[logger]") {
    const auto path = log_path("PatchFix.Tests.crash_line.log");
    logger::init(path);
    logger::get("test")->info("before");
    logger::crash().critical("VEH: {} line", "raw");
    logger::get("test")->info("after");
    logger::crash().warn("VEH: warned");

    const auto text = read_file(path);
    logger::shutdown();

    const auto raw = text.find("] [crash] [critical] VEH: raw line\r\n");
    REQUIRE(raw != std::string::npos);
    CHECK(text.find("] [test] [info] before") < raw);
    CHECK(text.find("] [test] [info] after") > raw);
    CHECK(text.contains("] [crash] [warning] VEH: warned\r\n"));
    CHECK(text.at(0) == '[');
}

TEST_CASE("A crash line longer than the buffer is cut and still ends the line", "[logger]") {
    const auto path = log_path("PatchFix.Tests.crash_long.log");
    logger::init(path);
    logger::crash().critical("{}", std::string(2000, 'x'));
    logger::get("test")->info("next");

    const auto text = read_file(path);
    logger::shutdown();

    const auto eol = text.find("\r\n");
    REQUIRE(eol != std::string::npos);
    CHECK(eol == 510);
    CHECK(text.substr(eol + 2).contains("] [test] [info] next"));
}

TEST_CASE("Crash line follows the log file across rotation", "[logger]") {
    const auto path = log_path("PatchFix.Tests.crash_rotation.log");
    logger::init(path, 256, 1);
    for (int i = 0; i < 8; ++i) {
        logger::get("test")->info("filler line {} to push the file past its size limit", i);
    }
    logger::crash().critical("VEH: after rotation");

    const auto current = read_file(path);
    const auto rotated = read_file(log_path("PatchFix.Tests.crash_rotation.1.log"));
    logger::shutdown();

    REQUIRE(rotated.contains("filler"));
    CHECK(current.contains("VEH: after rotation"));
    CHECK_FALSE(rotated.contains("VEH: after rotation"));
}

TEST_CASE("Crash line is dropped after shutdown", "[logger]") {
    const auto path = log_path("PatchFix.Tests.crash_shutdown.log");
    logger::init(path);
    logger::crash().critical("open");
    logger::shutdown();
    logger::crash().critical("VEH: too late");

    CHECK_FALSE(read_file(path).contains("VEH: too late"));
}

TEST_CASE("Crash line survives the logger being initialized again", "[logger]") {
    const auto path = log_path("PatchFix.Tests.crash_reinit.log");
    logger::init(path);
    logger::shutdown();
    logger::init(path);
    logger::crash().critical("VEH: second run");

    const auto text = read_file(path);
    logger::shutdown();

    CHECK(text.contains("VEH: second run"));
}
