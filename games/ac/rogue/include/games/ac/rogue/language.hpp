#pragma once

#include <cstdint>

#include <array>
#include <string>
#include <string_view>
#include <utility>

#include "core/hooks/registry/parsers.hpp"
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

    /// Language bitfield, one bit per `Language`.
    using bf = util::bitfield::mask_t<Language>;

    // clang-format off

    /// Every UI language shipped in any SKU, cross-referenced with PCGamingWiki.
    inline constexpr bf k_all_menu =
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
    inline constexpr bf k_all_subtitle = k_all_menu;
    static_assert(k_all_subtitle == 0x00343B7EU);

    /// Every voice-over language shipped in any SKU.
    inline constexpr bf k_all_audio =
        util::bitfield::bit(Language::English)     |
        util::bitfield::bit(Language::French)      |
        util::bitfield::bit(Language::Spanish)     |
        util::bitfield::bit(Language::German)      |
        util::bitfield::bit(Language::Italian)     |
        util::bitfield::bit(Language::Russian)     |
        util::bitfield::bit(Language::Brazil);
    static_assert(k_all_audio == 0x0004112EU);

    /// INI name of each `Language`, matching the enumerator names.
    inline constexpr auto k_language_names = std::to_array<std::pair<std::string_view, Language>>({
        {"None",        Language::None},
        {"English",     Language::English},
        {"French",      Language::French},
        {"Spanish",     Language::Spanish},
        {"Polish",      Language::Polish},
        {"German",      Language::German},
        {"ChineseTrad", Language::ChineseTrad},
        {"Hungarian",   Language::Hungarian},
        {"Italian",     Language::Italian},
        {"Japanese",    Language::Japanese},
        {"Czech",       Language::Czech},
        {"Korean",      Language::Korean},
        {"Russian",     Language::Russian},
        {"Dutch",       Language::Dutch},
        {"Danish",      Language::Danish},
        {"Norwegian",   Language::Norwegian},
        {"Swedish",     Language::Swedish},
        {"Portuguese",  Language::Portuguese},
        {"Brazil",      Language::Brazil},
        {"Finnish",     Language::Finnish},
        {"Arabic",      Language::Arabic},
        {"Mexican",     Language::Mexican},
        {"LocTest",     Language::LocTest},
    });

    // clang-format on

} // namespace games::ac::rogue

namespace hooks {
    /// Accepts the names in `k_language_names` in any case, or an index below
    /// `Language::_count`; anything else yields `Language::None`.
    template<>
    struct default_parser<games::ac::rogue::Language> {
        [[maybe_unused]] static auto operator()(const std::string &s)
            -> games::ac::rogue::Language {
            return detail::parse_enum(s,
                                      games::ac::rogue::k_language_names,
                                      games::ac::rogue::Language::None);
        }
    };
} // namespace hooks
