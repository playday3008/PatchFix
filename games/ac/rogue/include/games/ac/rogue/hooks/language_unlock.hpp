#pragma once

#include <cstddef>
#include <cstdint>

#include <array>
#include <optional>
#include <string_view>
#include <tuple>

#include <mini/ini.h>

#include "core/hooks/registry/config_base.hpp"
#include "core/hooks/registry/dep_list.hpp"
#include "core/hooks/registry/hook_traits.hpp"
#include "core/hooks/registry/ini_field.hpp"

#include "games/ac/rogue/game_data.hpp"
#include "games/ac/rogue/language.hpp"

namespace games::ac::rogue {
    struct LanguageUnlockHook {};
} // namespace games::ac::rogue

namespace hooks {
    template<>
    struct HookTraits<games::ac::rogue::LanguageUnlockHook> {
        using Addrs        = games::game_data<games::ac::Rogue>::ResolvedAddresses;
        using PatternField = std::optional<std::uintptr_t> Addrs::*;

        static constexpr std::string_view name = "LanguageUnlock";

        using hard_deps = dep_list<>;
        using soft_deps = dep_list<>;

        static constexpr auto required_patterns = std::array<PatternField, 3> {
            &Addrs::get_game_id,
            &Addrs::lang_bf_write,
            &Addrs::lang_setup,
        };
        static constexpr auto optional_patterns = std::array<PatternField, 2> {
            &Addrs::get_language,
            &Addrs::loc_init,
        };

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
