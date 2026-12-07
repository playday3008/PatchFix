#pragma once

#include <cstdint>

#include <utility>

#include "core/util/bitfield.hpp"

namespace games::ac::rogue {
    /// Language index as the game numbers it; each value is also the bit position in the language
    /// bitfields.
    // NOLINTNEXTLINE(readability-enum-initial-value)
    enum class Language : std::uint8_t {
        None        = 0, ///< No language; as a config value, keeps the game's own choice.
        English     = 1,
        French      = 2,
        Spanish     = 3,
        Polish      = 4,
        German      = 5,
        ChineseTrad = 6, ///< Traditional Chinese.
        Hungarian   = 7,
        Italian     = 8,
        Japanese    = 9,
        Czech       = 10,
        Korean      = 11,
        Russian     = 12,
        Dutch       = 13,
        Danish      = 14,
        Norwegian   = 15,
        Swedish     = 16,
        Portuguese  = 17,
        Brazil      = 18, ///< Brazilian Portuguese.
        Finnish     = 19,
        Arabic      = 20,
        Mexican     = 21, ///< Mexican Spanish.
        LocTest     = 22, ///< Localization test language, not shipped in any retail SKU.
        _count,
    };
    static_assert(util::bitfield::counted_enum<Language>);

    /// Set of languages, one bit per `Language`; the width the game stores them in.
    using LanguageMask = util::bitfield::mask_t<Language>;

    // clang-format off

    /// Every UI language shipped in any SKU, cross-referenced with PCGamingWiki.
    inline constexpr LanguageMask k_all_menu =
        util::bitfield::bit(Language::English)     |
        util::bitfield::bit(Language::French)      |
        util::bitfield::bit(Language::Spanish)     |
        util::bitfield::bit(Language::Polish)      |
        util::bitfield::bit(Language::German)      |
        util::bitfield::bit(Language::ChineseTrad) |
        util::bitfield::bit(Language::Italian)     |
        util::bitfield::bit(Language::Japanese)    |
        util::bitfield::bit(Language::Korean)      |
        util::bitfield::bit(Language::Russian)     |
        util::bitfield::bit(Language::Dutch)       |
        util::bitfield::bit(Language::Brazil)      |
        util::bitfield::bit(Language::Arabic)      |
        util::bitfield::bit(Language::Mexican);
    static_assert(k_all_menu == 0x00343B7EU);

    /// Same as `k_all_menu`: Rogue uses one bitfield for UI and subtitles.
    inline constexpr LanguageMask k_all_subtitle = k_all_menu;
    static_assert(k_all_subtitle == 0x00343B7EU);

    /// Every voice-over language shipped in any SKU.
    inline constexpr LanguageMask k_all_audio =
        util::bitfield::bit(Language::English)     |
        util::bitfield::bit(Language::French)      |
        util::bitfield::bit(Language::Spanish)     |
        util::bitfield::bit(Language::German)      |
        util::bitfield::bit(Language::Italian)     |
        util::bitfield::bit(Language::Russian)     |
        util::bitfield::bit(Language::Brazil);
    static_assert(k_all_audio == 0x0004112EU);

    // clang-format on

    /// Whether install restores the saved language.
    [[nodiscard]] constexpr auto
        should_restore(std::uint32_t saved, std::uint32_t ui, LanguageMask stock_mask) -> bool {
        return saved != ui && saved != 0 && saved <= std::to_underlying(Language::LocTest) &&
               !util::bitfield::has(stock_mask, static_cast<Language>(saved));
    }
} // namespace games::ac::rogue
