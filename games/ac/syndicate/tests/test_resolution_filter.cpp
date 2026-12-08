#include <catch2/catch_test_macros.hpp>

#include "games/ac/syndicate/resolution_filter.hpp"

using games::ac::syndicate::is_hidden;
using games::ac::syndicate::parse_hidden_ratios;

TEST_CASE("is_hidden drops only the listed ratios", "[syndicate][resolution]") {
    const auto hidden = parse_hidden_ratios("256:135");

    CHECK(is_hidden(4096, 2160, hidden));
    CHECK_FALSE(is_hidden(3840, 1600, hidden));
    CHECK_FALSE(is_hidden(2520, 1080, hidden));
    CHECK_FALSE(is_hidden(1366, 768, hidden));
    CHECK_FALSE(is_hidden(1360, 768, hidden));
    CHECK_FALSE(is_hidden(1280, 768, hidden));
    CHECK_FALSE(is_hidden(1920, 1080, hidden));
    CHECK_FALSE(is_hidden(2560, 1080, hidden));
}

TEST_CASE("is_hidden never hides a zero dimension", "[syndicate][resolution]") {
    const auto hidden = parse_hidden_ratios("256:135");

    CHECK_FALSE(is_hidden(0, 2160, hidden));
    CHECK_FALSE(is_hidden(4096, 0, hidden));
}

TEST_CASE("parse_hidden_ratios reduces entries and skips invalid ones", "[syndicate][resolution]") {
    const auto hidden = parse_hidden_ratios("256:135, 4096x2160, abc, 0:0, 16:, , 16:9");

    REQUIRE(hidden.count == 3);
    CHECK(hidden.skipped == 3);
    CHECK(hidden.items.at(0).w == 256);
    CHECK(hidden.items.at(0).h == 135);
    CHECK(hidden.items.at(1).w == 256);
    CHECK(hidden.items.at(1).h == 135);
    CHECK(hidden.items.at(2).w == 16);
    CHECK(hidden.items.at(2).h == 9);
    CHECK(is_hidden(1920, 1080, hidden));
}

TEST_CASE("parse_hidden_ratios of an empty list hides nothing", "[syndicate][resolution]") {
    const auto hidden = parse_hidden_ratios("");

    CHECK(hidden.count == 0);
    CHECK(hidden.skipped == 0);
    CHECK_FALSE(is_hidden(4096, 2160, hidden));
}

TEST_CASE("parse_hidden_ratios ignores entries beyond capacity", "[syndicate][resolution]") {
    const auto hidden = parse_hidden_ratios("1:1,2:3,3:4,4:5,5:6,6:7,7:8,8:9,9:10,10:11");

    CHECK(hidden.count == hidden.items.size());
    CHECK(hidden.skipped == 2);
    CHECK(is_hidden(8, 9, hidden));
    CHECK_FALSE(is_hidden(9, 10, hidden));
}

TEST_CASE("parse_hidden_ratios rejects values that overflow", "[syndicate][resolution]") {
    const auto hidden = parse_hidden_ratios("99999999999:1");

    CHECK(hidden.count == 0);
    CHECK(hidden.skipped == 1);
}

TEST_CASE("parse_hidden_ratios counts a space-separated list as one invalid entry",
          "[syndicate][resolution]") {
    const auto hidden = parse_hidden_ratios("256:135 21:9");

    CHECK(hidden.count == 0);
    CHECK(hidden.skipped == 1);
}
