#pragma once

#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <array>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

#include <mini/ini.h>

#include "core/hooks/registry/config_base.hpp"
#include "core/hooks/registry/dep_list.hpp"
#include "core/hooks/registry/hook_traits.hpp"
#include "core/hooks/registry/ini_field.hpp"
#include "core/hooks/registry/parsers.hpp"

#include "games/ac/rogue/game_data.hpp"
#include "games/ac/rogue/language.hpp"

namespace games::ac::rogue {
    // clang-format off

    /// INI name of each `Language`, matching the enumerator names, in enumerator order.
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

    static_assert(k_language_names.size() == std::to_underlying(Language::_count),
                  "every Language needs exactly one name");
    static_assert(std::ranges::all_of(std::views::enumerate(k_language_names),
                                      [](const auto &item) -> bool {
                                          const auto &[index, entry] = item;
                                          return std::cmp_equal(std::to_underlying(entry.second),
                                                                index);
                                      }),
                  "k_language_names must list the languages in enumerator order");
    // The parser matches names ignoring ASCII case, so a repeat would shadow a language.
    static_assert(std::ranges::none_of(std::views::enumerate(k_language_names),
                                       [](const auto &item) -> bool {
                                           const auto &[index, entry] = item;
                                           return std::ranges::contains(
                                               k_language_names | std::views::take(index),
                                               true,
                                               [&entry](const auto &earlier) -> bool {
                                                   return hooks::detail::ascii_iequal(
                                                       entry.first,
                                                       earlier.first);
                                               });
                                       }),
                  "k_language_names must not repeat a name, ignoring case");

    struct LanguageUnlockHook {};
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

    template<>
    struct HookTraits<games::ac::rogue::LanguageUnlockHook> {
        using Addrs        = games::game_data<games::ac::Rogue>::ResolvedAddresses;
        using PatternField = std::optional<std::uintptr_t> Addrs::*;

        static constexpr std::string_view name = "LanguageUnlock";

        using hard_deps = dep_list<>;
        using soft_deps = dep_list<>;

        static constexpr auto required_patterns = std::to_array<PatternField>({
            &Addrs::get_ui_language_call,
            &Addrs::menu_languages,
            &Addrs::audio_languages,
            &Addrs::language_index,
        });
        static constexpr auto optional_patterns = std::to_array<PatternField>({
            &Addrs::loc_manager,
            &Addrs::loc_reload_call,
            &Addrs::save_language_call,
        });

        struct Config : config_base<Config> {
            ini_field<bool>                       unlock_all {"Language", "UnlockAll", false};
            ini_field<games::ac::rogue::Language> ui_language {
                "Language", "UILanguage", games::ac::rogue::Language::None};

            static constexpr std::size_t field_count = 2;
            static constexpr auto        field_ptrs =
                std::tuple {&Config::unlock_all, &Config::ui_language};
        };

        static void on_reload(const Config &cfg);
        static auto install(const Addrs &addrs) -> bool;
    };
} // namespace hooks
