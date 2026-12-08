#pragma once

#include <cstdint>

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>

#include "core/hooks/registry/config_base.hpp"
#include "core/hooks/registry/dep_list.hpp"
#include "core/hooks/registry/hook_traits.hpp"
#include "core/hooks/registry/ini_field.hpp"

#include "games/ac/syndicate/game_data.hpp"
#include "games/ac/syndicate/resolution_filter.hpp"

namespace games::ac::syndicate {
    struct ResolutionFixHook {};
} // namespace games::ac::syndicate

namespace hooks {
    /// A comma-separated `W:H` / `WxH` list; see `parse_hidden_ratios`.
    template<>
    struct default_parser<games::ac::syndicate::HiddenRatios> {
        [[maybe_unused]] static auto operator()(const std::string &s)
            -> games::ac::syndicate::HiddenRatios {
            return games::ac::syndicate::parse_hidden_ratios(s);
        }
    };

    template<>
    struct HookTraits<games::ac::syndicate::ResolutionFixHook> {
        using Addrs        = games::game_data<games::ac::Syndicate>::ResolvedAddresses;
        using PatternField = std::optional<std::uintptr_t> Addrs::*;

        static constexpr std::string_view name = "ResolutionFix";

        using hard_deps = dep_list<>;
        using soft_deps = dep_list<>;

        static constexpr auto required_patterns = std::to_array<PatternField>({
            &Addrs::mode_insert,
        });
        static constexpr auto optional_patterns = std::array<PatternField, 0> {};

        struct Config : config_base<Config> {
            ini_field<games::ac::syndicate::HiddenRatios> hidden_ratios {
                "Display", "HiddenRatios", games::ac::syndicate::parse_hidden_ratios("256:135")};

            static constexpr std::size_t field_count = 1;
            static constexpr auto        field_ptrs  = std::tuple {&Config::hidden_ratios};
        };

        static auto install(const Addrs &addrs) -> bool;
        static void on_reload(const Config &cfg);
    };
} // namespace hooks
