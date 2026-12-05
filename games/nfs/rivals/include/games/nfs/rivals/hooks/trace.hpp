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

#include "games/nfs/rivals/game_data.hpp"
#include "games/nfs/rivals/hooks/pause.hpp"

namespace games::nfs::rivals {
    /// Logs engine state that decides how later fixes are built: whether the race vehicle's
    /// render transform is already interpolated, what the pause menu does to game audio, and
    /// which threads run the frame-interpolation callbacks. Off by default; research only.
    struct TraceHook {};
} // namespace games::nfs::rivals

namespace hooks {
    template<>
    struct HookTraits<games::nfs::rivals::TraceHook> {
        using Addrs        = games::game_data<games::nfs::Rivals>::ResolvedAddresses;
        using PatternField = std::optional<std::uintptr_t> Addrs::*;

        static constexpr std::string_view name = "Trace";

        using hard_deps = dep_list<>;
        using soft_deps = dep_list<games::nfs::rivals::PauseHook>;

        static constexpr auto required_patterns = std::to_array<PatternField>({
            &Addrs::rvc_frame_interpolation_update,
            &Addrs::sound_pause_event,
            &Addrs::screen_effect_post_query_update,
        });
        static constexpr auto optional_patterns = std::array<PatternField, 0> {};

        struct Config : config_base<Config> {
            ini_field<bool> trace {"Debug", "Trace", false};

            static constexpr std::size_t field_count = 1;
            static constexpr auto        field_ptrs  = std::tuple {&Config::trace};
        };

        static auto install(const Addrs &addrs) -> bool;
    };
} // namespace hooks
