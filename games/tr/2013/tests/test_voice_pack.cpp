#include <cstddef>

#include <array>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

#include "games/tr/2013/hooks/voice_language.hpp"

using games::tr::tr2013::is_voice_pack;
using games::tr::tr2013::voice_bigfile;

TEST_CASE("is_voice_pack rejects the stub bigfiles", "[tr2013][voice]") {
    CHECK_FALSE(is_voice_pack(0));
    CHECK_FALSE(is_voice_pack(152'400));
    CHECK_FALSE(is_voice_pack(183'700));
    CHECK_FALSE(is_voice_pack((64ULL << 20U) - 1));
}

TEST_CASE("is_voice_pack accepts the full bigfiles", "[tr2013][voice]") {
    CHECK(is_voice_pack(64ULL << 20U));
    CHECK(is_voice_pack(1'067'450'000));
}

TEST_CASE("voice_bigfile names the file the menu checks for every language id", "[tr2013][voice]") {
    constexpr std::array<std::string_view, 16> expected {
        "BIGFILE_ENGLISH.000.tiger",
        "BIGFILE_FRENCH.000.tiger",
        "BIGFILE_GERMAN.000.tiger",
        "BIGFILE_ITALIAN.000.tiger",
        "BIGFILE_SPANISH.000.tiger",
        "Japanese\\BIGFILE_JAPANESE.000.tiger",
        "BIGFILE_PORTUGUESE.000.tiger",
        "BIGFILE_POLISH.000.tiger",
        "BIGFILE_UKENGLISH.000.tiger",
        "BIGFILE_RUSSIAN.000.tiger",
        "BIGFILE_CZECH.000.tiger",
        "BIGFILE_DUTCH.000.tiger",
        "BIGFILE_HUNGARIAN.000.tiger",
        "BIGFILE_ARABIC.000.tiger",
        "BIGFILE_KOREAN.000.tiger",
        "BIGFILE_CHINESE.000.tiger",
    };
    for (std::size_t id = 0; id < expected.size(); ++id) {
        CAPTURE(id);
        CHECK(voice_bigfile(static_cast<int>(id), false) == expected.at(id));
    }
}

TEST_CASE("voice_bigfile has no file for ids outside the language table", "[tr2013][voice]") {
    CHECK(voice_bigfile(-1, false).empty());
    CHECK(voice_bigfile(16, true).empty());
}

TEST_CASE("voice_bigfile looks under Japanese for every language when the game does",
          "[tr2013][voice]") {
    CHECK(voice_bigfile(0, true) == "Japanese\\BIGFILE_ENGLISH.000.tiger");
    CHECK(voice_bigfile(10, true) == "Japanese\\BIGFILE_CZECH.000.tiger");
    CHECK(voice_bigfile(5, true) == "Japanese\\BIGFILE_JAPANESE.000.tiger");
}
