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

    /// Slack on the turn a tick's angular velocities allow, for the change of speed within it.
    inline constexpr float k_wheel_turn_slack = 1.5F;
    /// Least turn that can count as the angle being set rather than turned (a reset or a
    /// teleport), so a wheel at rest still turns a little.
    inline constexpr float k_wheel_jump_min = 1.0F;

    /// Spin angle `t` of the way from `a0` to `a1`, the angles of the previous and the latest
    /// tick, with `w0` and `w1` the wheel's angular velocities then and `tick` the length of a
    /// simulation tick in seconds. The angles are unwrapped, so the wheel turns forward through as
    /// many turns as it made, at any speed. A turn larger than the angular velocities allow in a
    /// tick means the angle was set, and `a1` is shown; a smaller one, as in a slowed tick, is
    /// still a turn. The result is reduced by whole turns, which a wheel cannot show.
    [[nodiscard]] inline auto
        wheel_spin_angle(float a0, float a1, float w0, float w1, float t, float tick) -> float {
        constexpr float two_pi = 6.2831853F;
        const float     turn   = a1 - a0;
        const float     allowed =
            (std::max(std::abs(w0), std::abs(w1)) * tick * k_wheel_turn_slack) + k_wheel_jump_min;
        if (!std::isfinite(turn) || !(std::abs(turn) <= allowed)) {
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
    /// rate unlocked the wheels turned in steps at the simulation rate. This blends the spin angle
    /// the two ticks recorded, which is never wrapped, so the wheel turns forward however fast it
    /// spins.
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
