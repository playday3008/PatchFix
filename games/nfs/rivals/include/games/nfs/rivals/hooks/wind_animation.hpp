#pragma once

#include <cstdint>

#include <algorithm>
#include <array>
#include <optional>
#include <string_view>

#include "core/hooks/registry/config_base.hpp"
#include "core/hooks/registry/dep_list.hpp"
#include "core/hooks/registry/hook_traits.hpp"

#include "games/nfs/rivals/game_data.hpp"
#include "games/nfs/rivals/hooks/settings_override.hpp"

namespace games::nfs::rivals {
    /// Frame time the wind animation's per-frame step was tuned for.
    inline constexpr float k_wind_frame_time = 1.0F / 30.0F;
    /// Longest frame time a step is scaled to, so a hitch moves the wind by a few steps at most.
    inline constexpr float k_wind_max_frame_time = 0.1F;

    /// Factor for a wind step taken once per frame, for a frame that took `frame_time` seconds:
    /// 1 at 30 FPS, so the wind moves as fast as at 30 FPS at any frame rate. No time, or a time
    /// that is not a positive number, gives 0.
    [[nodiscard]] inline auto wind_step_scale(float frame_time) -> float {
        if (!(frame_time > 0.0F)) {
            return 0.0F;
        }
        return std::min(frame_time, k_wind_max_frame_time) / k_wind_frame_time;
    }

    /// Keeps wind-driven mesh animation (foliage, trees, flags) at its 30 FPS speed. Each time
    /// the rigid and static mesh renderers build a wind-animated mesh, they add a step derived
    /// from the wind's strength to the mesh's animation phase, once per drawn frame and without
    /// the frame time, so above 30 FPS the wind swayed faster with the frame rate. This scales
    /// each step by the time the frame took, measured at the client update.
    struct WindAnimationHook {};
} // namespace games::nfs::rivals

namespace hooks {
    template<>
    struct HookTraits<games::nfs::rivals::WindAnimationHook> {
        using Addrs        = games::game_data<games::nfs::Rivals>::ResolvedAddresses;
        using PatternField = std::optional<std::uintptr_t> Addrs::*;

        static constexpr std::string_view name = "WindAnimation";

        using hard_deps = dep_list<games::nfs::rivals::SettingsOverrideHook>;
        using soft_deps = dep_list<>;

        static constexpr auto required_patterns = std::to_array<PatternField>({
            &Addrs::client_update,
            &Addrs::wind_rigid_step,
            &Addrs::wind_rigid_step_2,
            &Addrs::wind_static_step,
            &Addrs::wind_static_step_2,
        });
        static constexpr auto optional_patterns = std::array<PatternField, 0> {};

        using Config = empty_config;

        static auto install(const Addrs &addrs) -> bool;
    };
} // namespace hooks
