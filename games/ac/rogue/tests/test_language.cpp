#include <cstdint>

#include <utility>

#include <catch2/catch_test_macros.hpp>

#include "games/ac/rogue/language.hpp"

using games::ac::rogue::Language;
using games::ac::rogue::LanguageMask;
using games::ac::rogue::should_restore;

namespace {
    constexpr auto idx(Language l) -> std::uint32_t {
        return std::to_underlying(l);
    }

    constexpr LanguageMask  k_stock = util::bitfield::bit(Language::English) |
                                      util::bitfield::bit(Language::French);
    constexpr std::uint32_t k_ui    = idx(Language::English);
} // namespace

TEST_CASE("should_restore restores only a saved language the stock mask lacked",
          "[rogue][language]") {
    CHECK_FALSE(should_restore(0, k_ui, k_stock));
    CHECK(should_restore(idx(Language::LocTest), k_ui, k_stock));
    CHECK_FALSE(should_restore(idx(Language::LocTest) + 1, k_ui, k_stock));
    CHECK_FALSE(should_restore(idx(Language::Russian), idx(Language::Russian), k_stock));
    CHECK_FALSE(should_restore(idx(Language::French), k_ui, k_stock));
    CHECK(should_restore(idx(Language::Russian), k_ui, k_stock));
}
