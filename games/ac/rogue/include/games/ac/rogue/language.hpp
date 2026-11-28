#pragma once

#include <cstdint>

#include <array>
#include <string>
#include <string_view>
#include <utility>

#include "core/hooks/registry/parsers.hpp"
#include "core/util/bitfield.hpp"

namespace games::ac::rogue {
    // NOLINTNEXTLINE(readability-enum-initial-value)
    enum class Language : std::uint8_t {
        None        = 0,
        English     = 1,
        French      = 2,
        Spanish     = 3,
        Polish      = 4,
        German      = 5,
        ChineseTrad = 6,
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
        Brazil      = 18,
        Finnish     = 19,
        Arabic      = 20,
        Mexican     = 21,
        LocTest     = 22,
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
        util::bitfield::bit(Language::Italian)     |
        util::bitfield::bit(Language::Japanese)    |
        util::bitfield::bit(Language::Korean)      |
        util::bitfield::bit(Language::Russian)     |
        util::bitfield::bit(Language::Dutch)       |
        util::bitfield::bit(Language::Brazil)      |
        util::bitfield::bit(Language::Arabic)      |
        util::bitfield::bit(Language::Mexican);
    static_assert(k_all_menu == 0x00343B7EU);

    // Rogue shares one bitfield for UI + subtitles
    inline constexpr bf k_all_subtitle = k_all_menu;
    static_assert(k_all_subtitle == 0x00343B7EU);

    inline constexpr bf k_all_audio =
        util::bitfield::bit(Language::English)     |
        util::bitfield::bit(Language::French)      |
        util::bitfield::bit(Language::Spanish)     |
        util::bitfield::bit(Language::German)      |
        util::bitfield::bit(Language::Italian)     |
        util::bitfield::bit(Language::Russian)     |
        util::bitfield::bit(Language::Brazil);
    static_assert(k_all_audio == 0x0004112EU);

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
