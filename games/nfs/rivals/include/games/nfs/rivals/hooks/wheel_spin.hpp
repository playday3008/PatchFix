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
    /// `WheelNFS::State`, which the wheel's interpolating sim keeps for the previous and the latest
    /// tick: the wheel's rotation angle, integrated without wrapping, and its angular velocity.
    inline constexpr std::size_t k_wheel_state_angle            = 0x28;
    inline constexpr std::size_t k_wheel_state_angular_velocity = 0x48;
    /// `WheelNFS`: index of the axis the wheel spins about.
    inline constexpr std::size_t k_wheel_spin_axis = 0x228;

    /// Length of a simulation tick.
    inline constexpr float k_wheel_tick = 1.0F / 30.0F;
    /// Least difference between a tick's turn and the one its angular velocities account for at
    /// which the angle counts as set rather than turned (a reset or a teleport).
    inline constexpr float k_wheel_jump_min = 1.0F;

    /// Spin angle `t` of the way from `a0` to `a1`, the angles of the previous and the latest
    /// tick, with `w0` and `w1` the wheel's angular velocities then. The angles are unwrapped, so
    /// the wheel turns forward through as many turns as it made, at any speed. When the turn is
    /// far from what the angular velocities account for, the angle was set, and `a1` is shown.
    /// The result is reduced by whole turns, which a wheel cannot show.
    [[nodiscard]] inline auto wheel_spin_angle(float a0, float a1, float w0, float w1, float t)
        -> float {
        constexpr float two_pi   = 6.2831853F;
        const float     turn     = a1 - a0;
        const float     expected = (w0 + w1) * 0.5F * k_wheel_tick;
        if (!std::isfinite(turn) ||
            std::abs(turn - expected) > std::max(k_wheel_jump_min, 0.5F * std::abs(expected))) {
            return std::fmod(a1, two_pi);
        }
        const float k = std::isnan(t) ? 1.0F : std::clamp(t, 0.0F, 1.0F);
        return std::fmod(a0, two_pi) + (k * turn);
    }

    /// Rotation by `angle` radians about axis `axis` (0, 1 or 2) as the quaternion `(x, y, z, w)`
    /// the wheel stores, built as `WheelNFS::setRotation` does.
    [[nodiscard]] inline auto spin_quat(float angle, std::size_t axis) -> std::array<float, 4> {
        std::array<float, 4> q {0.0F, 0.0F, 0.0F, std::cos(angle * 0.5F)};
        q.at(axis) = std::sin(angle * 0.5F);
        return q;
    }

    /// Spins race car wheels between ticks. Each frame the wheel's interpolating sim blends its
    /// steering, suspension and contact between the previous and the latest tick, but takes the
    /// spin from the wheel's current rotation, which only changes on a tick, so with the frame
    /// rate unlocked the wheels turned in 30 Hz steps. This blends the spin angle the two ticks
    /// recorded, which is never wrapped, so the wheel turns forward however fast it spins.
    struct WheelSpinHook {};
} // namespace games::nfs::rivals

namespace hooks {
    template<>
    struct HookTraits<games::nfs::rivals::WheelSpinHook> {
        using Addrs        = games::game_data<games::nfs::Rivals>::ResolvedAddresses;
        using PatternField = std::optional<std::uintptr_t> Addrs::*;

        static constexpr std::string_view name = "WheelSpin";

        using hard_deps = dep_list<games::nfs::rivals::SettingsOverrideHook>;
        using soft_deps = dep_list<>;

        static constexpr auto required_patterns = std::to_array<PatternField>({
            &Addrs::wheel_interpolation_spin,
        });
        static constexpr auto optional_patterns = std::array<PatternField, 0> {};

        using Config = empty_config;

        static auto install(const Addrs &addrs) -> bool;
    };
} // namespace hooks
