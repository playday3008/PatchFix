#pragma once

#include <cstdint>

#include <array>
#include <atomic>
#include <optional>
#include <string_view>

#include <mini/ini.h>

#include "core/hooks/registry/config_base.hpp"
#include "core/hooks/registry/dep_list.hpp"
#include "core/hooks/registry/hook_traits.hpp"

#include "games/ac/rogue/game_data.hpp"

namespace games::ac::rogue {
    struct GameStateHook {};
} // namespace games::ac::rogue

namespace hooks {
    /// True between the game's unpause and its next pause, as seen by the `GameStateHook`
    /// sites; false until the first unpause.
    auto is_in_game() -> std::atomic<bool> &;

    template<>
    struct HookTraits<games::ac::rogue::GameStateHook> {
        using Addrs        = games::game_data<games::ac::Rogue>::ResolvedAddresses;
        using PatternField = std::optional<std::uintptr_t> Addrs::*;

        static constexpr std::string_view name = "GameState";

        using hard_deps = dep_list<>;
        using soft_deps = dep_list<>;

        static constexpr auto required_patterns = std::to_array<PatternField>({
            &Addrs::game_unpause,
            &Addrs::game_pause,
        });
        static constexpr auto optional_patterns = std::to_array<PatternField>({
            &Addrs::game_pause2,
        });

        using Config = empty_config;

        static auto install(const Addrs &addrs) -> bool;
    };
} // namespace hooks
