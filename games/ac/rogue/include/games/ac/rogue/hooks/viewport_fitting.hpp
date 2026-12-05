#pragma once

#include <cstddef>
#include <cstdint>

#include <array>
#include <atomic>
#include <optional>
#include <string_view>
#include <tuple>

#include <mini/ini.h>

#include "core/hooks/registry/config_base.hpp"
#include "core/hooks/registry/dep_list.hpp"
#include "core/hooks/registry/hook_traits.hpp"
#include "core/hooks/registry/ini_field.hpp"
#include "core/hooks/registry/parsers.hpp"

#include "games/ac/rogue/game_data.hpp"
#include "games/ac/rogue/hooks/game_state.hpp"

namespace games::ac::rogue {
    struct ViewportFittingHook {};
} // namespace games::ac::rogue

namespace hooks {
    /// Aspect ratio the viewport is fitted to: the configured `AspectRatio` when set, else the
    /// display width over height last seen by the viewport fit. Starts at `k_default_aspect`.
    auto current_aspect() -> std::atomic<float> &;

    template<>
    struct HookTraits<games::ac::rogue::ViewportFittingHook> {
        using Addrs        = games::game_data<games::ac::Rogue>::ResolvedAddresses;
        using PatternField = std::optional<std::uintptr_t> Addrs::*;

        static constexpr std::string_view name = "ViewportFitting";

        using hard_deps = dep_list<>;
        using soft_deps = dep_list<games::ac::rogue::GameStateHook>;

        static constexpr auto required_patterns = std::to_array<PatternField>({
            &Addrs::viewport_ratio_load,
            &Addrs::viewport_ratio_mul,
        });
        static constexpr auto optional_patterns = std::to_array<PatternField>({
            &Addrs::coord_transform,
        });

        struct Config : config_base<Config> {
            ini_field<float, ratio_parser> aspect_ratio {"Display", "AspectRatio", 0.0F};

            static constexpr std::size_t field_count = 1;
            static constexpr auto        field_ptrs  = std::tuple {&Config::aspect_ratio};
        };

        static void on_reload(const Config &cfg);
        static auto install(const Addrs &addrs) -> bool;
    };
} // namespace hooks
