#pragma once

#include <cstdint>

#include <array>
#include <optional>
#include <string_view>

#include "core/hooks/registry/config_base.hpp"
#include "core/hooks/registry/dep_list.hpp"
#include "core/hooks/registry/hook_traits.hpp"

#include "games/nfs/rivals/game_data.hpp"
#include "games/nfs/rivals/hooks/settings_override.hpp"

namespace games::nfs::rivals {
    /// Frame time the loose-part wobble amplitude was tuned for.
    inline constexpr float k_loose_part_frame_time = 1.0F / 30.0F;

    /// Keeps damaged parts that hang off a car (a loose hood, bumper or door) swinging as they do
    /// at 30 FPS. Their client-side hinge runs every frame and adds `sin(phase) * amplitude` to the
    /// part's angle on each run without scaling it by the frame time, so with the frame rate
    /// unlocked the parts swung several times wider and, driving the hinge's spring harder,
    /// faster. This scales that amplitude by the frame time over 1/30 s, capped at 1.
    struct LoosePartWobbleHook {};
} // namespace games::nfs::rivals

namespace hooks {
    template<>
    struct HookTraits<games::nfs::rivals::LoosePartWobbleHook> {
        using Addrs        = games::game_data<games::nfs::Rivals>::ResolvedAddresses;
        using PatternField = std::optional<std::uintptr_t> Addrs::*;

        static constexpr std::string_view name = "LoosePartWobble";

        using hard_deps = dep_list<games::nfs::rivals::SettingsOverrideHook>;
        using soft_deps = dep_list<>;

        static constexpr auto required_patterns = std::to_array<PatternField>({
            &Addrs::loose_part_wobble_amplitude,
        });
        static constexpr auto optional_patterns = std::array<PatternField, 0> {};

        using Config = empty_config;

        static auto install(const Addrs &addrs) -> bool;
    };
} // namespace hooks
