#pragma once

#include <cmath>
#include <cstddef>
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
    /// Frame time the map's cursor and zoom were tuned for.
    inline constexpr float k_map_frame_time = 1.0F / 30.0F;
    /// `UISubMenuMapWidgetEntityData::FrictionalForce`: share of the cursor velocity lost per
    /// frame.
    inline constexpr std::size_t k_map_data_friction = 0x108;

    /// Share of a velocity left after `frames` frames (possibly fractional) that each keep
    /// `1 - friction` of it. A friction outside [0, 1] keeps all or nothing, since a negative base
    /// has no fractional power.
    [[nodiscard]] inline auto frames_retained(float friction, float frames) -> float {
        return std::pow(std::clamp(1.0F - friction, 0.0F, 1.0F), frames);
    }

    /// What a per-frame impulse adds up to over `frames` frames (possibly fractional) of
    /// `v = v * (1 - friction) + impulse`, in units of the impulse: the sum of the geometric
    /// series, or `frames` without friction. A friction above 1 counts as 1: nothing is kept, so
    /// the sum is the last impulse.
    [[nodiscard]] inline auto frames_impulse_gain(float friction, float frames) -> float {
        const float f = std::clamp(friction, 0.0F, 1.0F);
        if (f <= 0.0F) {
            return frames;
        }
        return (1.0F - frames_retained(f, frames)) / f;
    }

    /// Keeps the world map's cursor and zoom at their 30 FPS speed. Each frame the map widget
    /// takes `1 - FrictionalForce` of the cursor velocity and adds the stick input to it, both
    /// per frame, then moves the cursor by the velocity times the frame time squared, and zooms by
    /// the zoom rate times the frame time squared. Above 30 FPS both covered a fraction of the
    /// distance per second. This applies the velocity decay and input for the frames' worth of
    /// time that passed, and moves and zooms by the frame time times 1/30 s.
    struct MapCursorHook {};
} // namespace games::nfs::rivals

namespace hooks {
    template<>
    struct HookTraits<games::nfs::rivals::MapCursorHook> {
        using Addrs        = games::game_data<games::nfs::Rivals>::ResolvedAddresses;
        using PatternField = std::optional<std::uintptr_t> Addrs::*;

        static constexpr std::string_view name = "MapCursor";

        using hard_deps = dep_list<games::nfs::rivals::SettingsOverrideHook>;
        using soft_deps = dep_list<>;

        static constexpr auto required_patterns = std::to_array<PatternField>({
            &Addrs::map_cursor_decay,
            &Addrs::map_cursor_impulse,
            &Addrs::map_cursor_move,
            &Addrs::map_zoom_step,
        });
        static constexpr auto optional_patterns = std::array<PatternField, 0> {};

        using Config = empty_config;

        static auto install(const Addrs &addrs) -> bool;
    };
} // namespace hooks
