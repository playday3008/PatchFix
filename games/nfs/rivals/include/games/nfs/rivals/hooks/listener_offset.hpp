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
    /// Audio object: the listener offset the sim ticks added up since the listener last applied
    /// it, in the camera's axes.
    inline constexpr std::size_t k_audio_listener_offset = 0x110;
    /// Object behind the sim tick global: pointer to the sim tick counter, a dword.
    inline constexpr std::size_t k_sim_tick_counter = 0x60;

    /// The listener offset to apply on each listener update: one sim tick's offset, held until
    /// the next tick. Not thread-safe.
    class OffsetHold {
        std::optional<std::uint32_t> tick_;      ///< Sim tick of the previous update.
        std::array<float, 3>         offset_ {}; ///< One tick's offset as of the latest tick.

      public:
        /// For an update at sim tick `tick`, with `accumulated` the offset the ticks since the
        /// previous update added up: the offset to apply. Without a tick it is the latest tick's;
        /// with several, their average. The first update counts as one tick.
        auto apply(std::uint32_t tick, std::array<float, 3> accumulated) -> std::array<float, 3> {
            // Unsigned difference, so the counter may wrap.
            const std::uint32_t ticks = tick_ ? tick - *tick_ : 1U;
            tick_                     = tick;
            if (ticks != 0) {
                const auto n = static_cast<float>(ticks);
                for (std::size_t i = 0; i < offset_.size(); ++i) {
                    offset_.at(i) = accumulated.at(i) / n;
                }
            }
            return offset_;
        }

        /// Makes the next update the first.
        void reset() { tick_.reset(); }
    };

    /// Keeps the listener where the camera puts it on every frame. The hood camera moves the
    /// listener off the camera by a fixed offset, which its entity adds to the audio object once
    /// per sim tick and the listener applies and clears once per frame. With the frame rate above
    /// the simulation rate only the frames right after a tick had the offset, so the listener
    /// jumped back and forth at the tick rate: in the hood camera the engine pumped at 30 Hz and
    /// lost about 6 dB. This applies the latest tick's offset on every frame, and one tick's
    /// worth on a frame that ran several ticks.
    struct ListenerOffsetHook {};
} // namespace games::nfs::rivals

namespace hooks {
    template<>
    struct HookTraits<games::nfs::rivals::ListenerOffsetHook> {
        using Addrs        = games::game_data<games::nfs::Rivals>::ResolvedAddresses;
        using PatternField = std::optional<std::uintptr_t> Addrs::*;

        static constexpr std::string_view name = "ListenerOffset";

        using hard_deps = dep_list<>;
        using soft_deps = dep_list<>;

        static constexpr auto required_patterns = std::to_array<PatternField>({
            &Addrs::listener_offset_apply,
            &Addrs::sim_tick_ref,
        });
        static constexpr auto optional_patterns = std::array<PatternField, 0> {};

        using Config = empty_config;

        static auto install(const Addrs &addrs) -> bool;
    };
} // namespace hooks
