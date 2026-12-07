#pragma once

#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <array>
#include <optional>
#include <string_view>
#include <tuple>

#include "core/hooks/registry/config_base.hpp"
#include "core/hooks/registry/dep_list.hpp"
#include "core/hooks/registry/hook_traits.hpp"
#include "core/hooks/registry/ini_field.hpp"

#include "games/tr/2013/game_data.hpp"

namespace games::tr::tr2013 {
    struct FrameLimiterHook {};

    /// Caps below this, and NaN, turn the limiter off.
    inline constexpr float k_min_cap = 1.0F;

    /// Lowest cap actually applied. The game's timestep clamps the average of the last six frame
    /// deltas at 66666 us, so a frame rate held below 15 FPS runs the game in slow motion. Caps
    /// from `k_min_cap` up to this value are raised to it.
    inline constexpr float k_floor_cap = 15.0F;

    /// Clock ticks per frame for `cap` frames per second, or 0 for off when `cap` is below
    /// `k_min_cap`. Caps below `k_floor_cap` are raised to it.
    [[nodiscard]] inline auto frame_period(float cap, std::int64_t ticks_per_second)
        -> std::int64_t {
        if (!(cap >= k_min_cap)) {
            return 0;
        }
        return static_cast<std::int64_t>(static_cast<double>(ticks_per_second) /
                                         static_cast<double>(std::max(cap, k_floor_cap)));
    }

    /// Schedules frame starts one period apart, in clock ticks. A frame that arrives late starts at
    /// once without shifting the schedule, so the average rate holds; one that is a full period or
    /// more behind (a load, an alt-tab) restarts the schedule instead of letting the next frames
    /// run back to back. Not thread-safe.
    class FramePacer {
        std::int64_t next_ {0};   ///< Scheduled start of the next frame.
        std::int64_t period_ {0}; ///< Period the schedule was built for; 0 when idle.

      public:
        /// Ticks to wait from `now` before this frame may start; 0 means go now. A `period` of 0 or
        /// less disables pacing and forgets the schedule, and a changed `period` restarts it.
        [[nodiscard]] auto due(std::int64_t now, std::int64_t period) -> std::int64_t {
            if (period <= 0) {
                period_ = 0;
                return 0;
            }
            if (period != period_ || now - next_ >= period) {
                period_ = period;
                next_   = now + period;
                return 0;
            }
            const std::int64_t wait = std::max<std::int64_t>(next_ - now, 0);
            next_ += period;
            return wait;
        }
    };
} // namespace games::tr::tr2013

namespace hooks {
    template<>
    struct HookTraits<games::tr::tr2013::FrameLimiterHook> {
        using Addrs        = games::game_data<games::tr::TR2013>::ResolvedAddresses;
        using PatternField = std::optional<std::uintptr_t> Addrs::*;

        static constexpr std::string_view name = "FrameLimiter";

        using hard_deps = dep_list<>;
        using soft_deps = dep_list<>;

        static constexpr auto required_patterns = std::to_array<PatternField>({
            &Addrs::frame_timestep,
        });
        static constexpr auto optional_patterns = std::array<PatternField, 0> {};

        struct Config : config_base<Config> {
            ini_field<float> cap {"FPS", "FrameCap", 0.0F};

            static constexpr std::size_t field_count = 1;
            static constexpr auto        field_ptrs  = std::tuple {&Config::cap};
        };

        static auto install(const Addrs &addrs) -> bool;
        static void on_reload(const Config &cfg);
    };
} // namespace hooks
