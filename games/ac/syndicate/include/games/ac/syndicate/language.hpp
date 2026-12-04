#pragma once

#include <cstdint>

#include "core/util/bitfield.hpp"

namespace games::ac::syndicate {
    /// Syndicate's language indices, also the bit positions in the per-category language
    /// bitfields. Rogue's order with `ChineseSimp` inserted at 7, so every later index is one
    /// higher than Rogue's.
    // NOLINTNEXTLINE(readability-enum-initial-value)
    enum class Language : std::uint8_t {
        None        = 0, ///< No language; none of the masks below sets bit 0.
        English     = 1,
        French      = 2,
        Spanish     = 3,
        Polish      = 4,
        German      = 5,
        ChineseTrad = 6, ///< Traditional Chinese.
        ChineseSimp = 7, ///< Simplified Chinese.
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
        Brazil      = 19, ///< Brazilian Portuguese.
        Finnish     = 20,
        Arabic      = 21,
        Mexican     = 22, ///< Mexican Spanish.
        LocTest     = 23, ///< Localization test language, for development only.
        _count,
    };
    static_assert(util::bitfield::counted_enum<Language>);

    /// One bit per `Language`, the layout of the game's language availability bitfields.
    using LanguageMask = util::bitfield::mask_t<Language>;

    // clang-format off

    /// Menu languages that ship in any retail SKU, per PCGamingWiki: every `Language` except
    /// `None`, `Portuguese` and `LocTest`.
    inline constexpr LanguageMask k_all_menu =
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

    /// Subtitle languages shipped in any SKU; the same set as `k_all_menu`.
    inline constexpr LanguageMask k_all_subtitle = k_all_menu;
    static_assert(k_all_subtitle == 0x007BFFFEU);

    /// Audio languages shipped in any SKU.
    inline constexpr LanguageMask k_all_audio =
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
