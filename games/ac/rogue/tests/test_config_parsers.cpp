#include <string>
#include <utility>

#include <catch2/catch_test_macros.hpp>

#include "games/ac/rogue/hooks/display_detection.hpp"
#include "games/ac/rogue/hooks/fov_correction.hpp"
#include "games/ac/rogue/hooks/language_unlock.hpp"

using games::ac::rogue::FovMode;
using games::ac::rogue::Language;
using games::ac::rogue::MultiMonitor;

namespace {
    template<typename E>
    auto parse(const std::string &s) -> E {
        return hooks::default_parser<E> {}(s);
    }
} // namespace

TEST_CASE("Language parser accepts every name in any case", "[rogue][parsers]") {
    for (const auto &[name, lang] : games::ac::rogue::k_language_names) {
        CHECK(parse<Language>(std::string(name)) == lang);
    }
    CHECK(parse<Language>("english") == Language::English);
    CHECK(parse<Language>("CHINESETRAD") == Language::ChineseTrad);
    CHECK(parse<Language>("loctest") == Language::LocTest);
}

TEST_CASE("Language parser takes every index below Language::_count", "[rogue][parsers]") {
    constexpr auto count = std::to_underlying(Language::_count);
    CHECK(parse<Language>("0") == Language::None);
    CHECK(parse<Language>("12") == Language::Russian);
    CHECK(parse<Language>(std::to_string(count - 1)) == static_cast<Language>(count - 1));
    CHECK(parse<Language>(std::to_string(count)) == Language::None);
}

TEST_CASE("MultiMonitor parser takes names, the Triple alias and indices", "[rogue][parsers]") {
    CHECK(parse<MultiMonitor>("Auto") == MultiMonitor::Auto);
    CHECK(parse<MultiMonitor>("Single") == MultiMonitor::ForceSingle);
    CHECK(parse<MultiMonitor>("Multi") == MultiMonitor::ForceMulti);
    CHECK(parse<MultiMonitor>("Triple") == MultiMonitor::ForceMulti);
    CHECK(parse<MultiMonitor>("SINGLE") == MultiMonitor::ForceSingle);
    CHECK(parse<MultiMonitor>("triple") == MultiMonitor::ForceMulti);

    CHECK(parse<MultiMonitor>("0") == MultiMonitor::Auto);
    CHECK(parse<MultiMonitor>("1") == MultiMonitor::ForceSingle);
    CHECK(parse<MultiMonitor>("2") == MultiMonitor::ForceMulti);
}

TEST_CASE("MultiMonitor parser falls back to Auto", "[rogue][parsers]") {
    CHECK(parse<MultiMonitor>("3") == MultiMonitor::Auto);
    CHECK(parse<MultiMonitor>("ForceMulti") == MultiMonitor::Auto);
}

TEST_CASE("FovMode parser takes names in any case and indices", "[rogue][parsers]") {
    CHECK(parse<FovMode>("Auto") == FovMode::Auto);
    CHECK(parse<FovMode>("VertPlus") == FovMode::VertPlus);
    CHECK(parse<FovMode>("HorPlus") == FovMode::HorPlus);
    CHECK(parse<FovMode>("vertplus") == FovMode::VertPlus);
    CHECK(parse<FovMode>("HORPLUS") == FovMode::HorPlus);

    CHECK(parse<FovMode>("0") == FovMode::Auto);
    CHECK(parse<FovMode>("1") == FovMode::VertPlus);
    CHECK(parse<FovMode>("2") == FovMode::HorPlus);
}

TEST_CASE("FovMode parser falls back to Auto", "[rogue][parsers]") {
    CHECK(parse<FovMode>("3") == FovMode::Auto);
    CHECK(parse<FovMode>("Hor+") == FovMode::Auto);
}
