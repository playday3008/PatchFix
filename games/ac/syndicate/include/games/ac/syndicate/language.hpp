#pragma once

#include <cstdint>

#include "core/util/bitfield.hpp"

namespace games::ac::syndicate {
    // NOLINTNEXTLINE(readability-enum-initial-value)
    enum class Language : std::uint8_t {
        None        = 0,
        English     = 1,
        French      = 2,
        Spanish     = 3,
        Polish      = 4,
        German      = 5,
        ChineseTrad = 6,
        ChineseSimp = 7,
        Hungarian   = 8,
        Italian     = 9,
        Japanese    = 10,
        Czech       = 11,
        Korean      = 12,
        Russian     = 13,
        Dutch       = 14,
        Danish      = 15,
        Norwegian   = 16,
        Swedish     = 17,
        Portuguese  = 18,
        Brazil      = 19,
        Finnish     = 20,
        Arabic      = 21,
        Mexican     = 22,
        LocTest     = 23,
        _count,
    };
    static_assert(util::bitfield::counted_enum<Language>);

    using bf = util::bitfield::mask_t<Language>;

    // clang-format off

    // All languages that exist across any SKU (PCGamingWiki cross-reference)
    inline constexpr bf k_all_menu =
        util::bitfield::bit(Language::English)     |
        util::bitfield::bit(Language::French)      |
        util::bitfield::bit(Language::Spanish)     |
        util::bitfield::bit(Language::Polish)      |
        util::bitfield::bit(Language::German)      |
        util::bitfield::bit(Language::ChineseTrad) |
        util::bitfield::bit(Language::ChineseSimp) |
        util::bitfield::bit(Language::Hungarian)   |
        util::bitfield::bit(Language::Italian)     |
        util::bitfield::bit(Language::Japanese)    |
        util::bitfield::bit(Language::Czech)       |
        util::bitfield::bit(Language::Korean)      |
        util::bitfield::bit(Language::Russian)     |
        util::bitfield::bit(Language::Dutch)       |
        util::bitfield::bit(Language::Danish)      |
        util::bitfield::bit(Language::Norwegian)   |
        util::bitfield::bit(Language::Swedish)     |
        util::bitfield::bit(Language::Brazil)      |
        util::bitfield::bit(Language::Finnish)     |
        util::bitfield::bit(Language::Arabic)      |
        util::bitfield::bit(Language::Mexican);
    static_assert(k_all_menu == 0x007BFFFEU);

    inline constexpr bf k_all_subtitle = k_all_menu;
    static_assert(k_all_subtitle == 0x007BFFFEU);

    inline constexpr bf k_all_audio =
        util::bitfield::bit(Language::English)     |
        util::bitfield::bit(Language::French)      |
        util::bitfield::bit(Language::Spanish)     |
        util::bitfield::bit(Language::German)      |
        util::bitfield::bit(Language::Italian)     |
        util::bitfield::bit(Language::Japanese)    |
        util::bitfield::bit(Language::Russian)     |
        util::bitfield::bit(Language::Brazil)      |
        util::bitfield::bit(Language::Arabic)      |
        util::bitfield::bit(Language::Mexican);
    static_assert(k_all_audio == 0x0068262EU);

    // clang-format on

} // namespace games::ac::syndicate
