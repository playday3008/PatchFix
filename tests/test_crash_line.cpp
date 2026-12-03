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

TEST_CASE("Crash line lands in the log file as a crash logger line", "[logger]") {
    const auto path = log_path("PatchFix.Tests.crash_line.log");
    logger::init(path);
    logger::crash().critical("before");
    logger::write_crash_line("VEH: raw line");
    logger::crash().critical("after");

    const auto text = read_file(path);
    logger::shutdown();

    const auto raw = text.find("] [crash] [critical] VEH: raw line\r\n");
    REQUIRE(raw != std::string::npos);
    CHECK(text.find("before") < raw);
    CHECK(text.find("after") > raw);
    CHECK(text.at(0) == '[');
}

TEST_CASE("Crash line follows the log file across rotation", "[logger]") {
    const auto path = log_path("PatchFix.Tests.crash_rotation.log");
    logger::init(path, 256, 1);
    for (int i = 0; i < 8; ++i) {
        logger::crash().critical("filler line {} to push the file past its size limit", i);
    }
    logger::write_crash_line("VEH: after rotation");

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
    logger::write_crash_line("VEH: too late");

    CHECK_FALSE(read_file(path).contains("VEH: too late"));
}

TEST_CASE("Crash line survives the logger being initialized again", "[logger]") {
    const auto path = log_path("PatchFix.Tests.crash_reinit.log");
    logger::init(path);
    logger::shutdown();
    logger::init(path);
    logger::write_crash_line("VEH: second run");

    const auto text = read_file(path);
    logger::shutdown();

    CHECK(text.contains("VEH: second run"));
}
