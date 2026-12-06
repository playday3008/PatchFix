#pragma once

#include <cstddef>
#include <cstdint>

#include <array>
#include <optional>
#include <string_view>

#include "core/hooks/registry/config_base.hpp"
#include "core/hooks/registry/dep_list.hpp"
#include "core/hooks/registry/hook_traits.hpp"

#include "games/nfs/rivals/game_data.hpp"

namespace games::nfs::rivals {
    /// Ginsu player: output samples the current render call produces.
    inline constexpr std::size_t k_ginsu_samples_requested = 0x8C;
    /// Ginsu player: samples left in the frequency slew.
    inline constexpr std::size_t k_ginsu_slew_remaining = 0x218;

    /// Fixes car engine sounds above 30 FPS. Engines are played by the Ginsu granular synth,
    /// which spaces the grains of a recorded engine by its current frequency. On every audio
    /// block whose target frequency changed since the last one, the synth restarts a 33 ms slew
    /// from the current frequency and evaluates it at the start of the slew, that is at the
    /// current frequency, before counting the block's samples off. The game sets the target once
    /// per frame: at 30 FPS most blocks see no change and the slew moves on, but at higher frame
    /// rates nearly every block restarts it, the frequency barely moves and the grains play far
    /// apart. This starts each new slew already advanced by the block being rendered, so the
    /// frequency reaches the slew's end of block on every block, whatever the frame rate.
    struct EngineSoundHook {};
} // namespace games::nfs::rivals

namespace hooks {
    template<>
    struct HookTraits<games::nfs::rivals::EngineSoundHook> {
        using Addrs        = games::game_data<games::nfs::Rivals>::ResolvedAddresses;
        using PatternField = std::optional<std::uintptr_t> Addrs::*;

        static constexpr std::string_view name = "EngineSound";

        using hard_deps = dep_list<>;
        using soft_deps = dep_list<>;

        static constexpr auto required_patterns = std::to_array<PatternField>({
            &Addrs::ginsu_slew_restart,
        });
        static constexpr auto optional_patterns = std::array<PatternField, 0> {};

        using Config = empty_config;

        static auto install(const Addrs &addrs) -> bool;
    };
} // namespace hooks
