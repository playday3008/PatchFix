#pragma once

#include <cstddef>
#include <cstdint>

#include <array>
#include <optional>
#include <string_view>
#include <tuple>

#include "core/hooks/registry/config_base.hpp"
#include "core/hooks/registry/dep_list.hpp"
#include "core/hooks/registry/hook_traits.hpp"
#include "core/hooks/registry/ini_field.hpp"

#include "games/ac/syndicate/game_data.hpp"

namespace games::ac::syndicate {
    struct LanguageUnlockHook {};
} // namespace games::ac::syndicate

namespace hooks {
    template<>
    struct HookTraits<games::ac::syndicate::LanguageUnlockHook> {
        using Addrs        = games::game_data<games::ac::Syndicate>::ResolvedAddresses;
        using PatternField = std::optional<std::uintptr_t> Addrs::*;

        static constexpr std::string_view name = "LanguageUnlock";

        using hard_deps = dep_list<>;
        using soft_deps = dep_list<>;

        static constexpr auto required_patterns = std::to_array<PatternField>({
            &Addrs::menu_languages,
            &Addrs::audio_languages,
            &Addrs::subtitle_languages,
        });
        static constexpr auto optional_patterns = std::array<PatternField, 0> {};

        struct Config : config_base<Config> {
            ini_field<bool> unlock_all {"Language", "UnlockAll", false};
            ini_field<bool> include_loctest {"Language", "IncludeLocTest", false};

            static constexpr std::size_t field_count = 2;
            static constexpr auto        field_ptrs =
                std::tuple {&Config::unlock_all, &Config::include_loctest};
        };

        // No on_reload: the masks are widened once, at install.
        static auto install(const Addrs &addrs) -> bool;
    };
} // namespace hooks
