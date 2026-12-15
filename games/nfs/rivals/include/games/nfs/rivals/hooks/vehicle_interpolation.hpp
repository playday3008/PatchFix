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
#include "games/nfs/rivals/hooks/settings_override.hpp"
#include "games/nfs/rivals/transform_interp.hpp"

namespace games::nfs::rivals {
    /// `ClientRaceVehicleComponent` -> its `ClientRaceVehicleEntity`, through the component
    /// collection: `entity = **(component + 8)`.
    inline constexpr std::size_t k_component_collection = 0x08;
    /// `ClientRaceVehicleEntity` -> its race vehicle component, used to check the link above.
    inline constexpr std::size_t k_vehicle_entity_component = 0x618;
    /// Entity -> component collection, whose root slot holds the entity's world transform.
    inline constexpr std::size_t k_entity_collection = 0x38;
    /// `ClientRaceVehicleComponent` property writers the game publishes every sim tick to the
    /// nodes its data connects: `RaceVehicleTransform` (the simulated transform, world-space
    /// marked) and `RaceVehicleBodyTransform` (the physics body transform, the same pose as the
    /// entity root).
    inline constexpr std::size_t k_rvc_transform_property = 0x760;
    inline constexpr std::size_t k_rvc_body_property      = 0x7D0;
    /// `ClientRaceVehicleComponent::m_raceVehicleTransformCache`, the value published through
    /// `k_rvc_transform_property` on the latest tick; the vehicle UI places its markers from it.
    inline constexpr std::size_t k_rvc_transform_cache = 0x1360;
    /// `ClientRaceVehicleEntity`: its physics body (whose linear velocity the HUD sway reads) and
    /// its acceleration.
    inline constexpr std::size_t k_vehicle_entity_body         = 0x3E8;
    inline constexpr std::size_t k_vehicle_entity_acceleration = 0x2350;
    /// `ClientRaceLightComponent`: its `ClientRaceVehicleComponent`, and the writer of the body
    /// transform its lights (headlight beams among them) follow, published only on sim ticks.
    inline constexpr std::size_t k_light_vehicle_component = 0x180;
    inline constexpr std::size_t k_light_body_property     = 0x2C0;
    /// `ClientRaceLightComponent` vtable slot of `onPostPhysicsUpdateSync(updateInfo)`, run once
    /// per sim tick, which reads the vehicle's physics pose and publishes it.
    inline constexpr std::size_t k_light_slot_post_physics = 0x160;
    /// `ClientFxComponent`: its `ClientRaceVehicleComponent`, its effect groups (16-byte entries,
    /// each led by the group, from `+0x38` to `+0x40`), and the copy of the vehicle's root it
    /// places their emitters from, taken each tick.
    inline constexpr std::size_t k_fx_vehicle_component = 0x198;
    inline constexpr std::size_t k_fx_groups_begin      = 0x38;
    inline constexpr std::size_t k_fx_groups_end        = 0x40;
    inline constexpr std::size_t k_fx_group_entry_size  = 0x10;
    inline constexpr std::size_t k_fx_root              = 0x5C0;
    /// FX effect group: its `ClientFxComponent`.
    inline constexpr std::size_t k_fx_group_component = 0xB8;
    /// `ClientFxComponent` wheel effects: one state per wheel, 0x58 apart from `+0x678`, holding
    /// the handles of its four contact effects (tire smoke, dust, sparks) from `+0x30` and of its
    /// surface volume effect (puddle splashes) at `+0x40`, live while the volume at `+0x48` is set.
    inline constexpr std::size_t k_fx_wheel_states        = 0x678;
    inline constexpr std::size_t k_fx_wheel_state_size    = 0x58;
    inline constexpr std::size_t k_fx_wheel_count         = 4;
    inline constexpr std::size_t k_fx_wheel_handles       = 0x30;
    inline constexpr std::size_t k_fx_wheel_handle_count  = 4;
    inline constexpr std::size_t k_fx_wheel_volume_handle = 0x40;
    inline constexpr std::size_t k_fx_wheel_volume        = 0x48;
    /// Active aero component (spoilers and air brakes): its `ClientRaceVehicleComponent`, the
    /// eight values its per-tick update eases towards speed-dependent targets, and the eight
    /// float property writers (0x28 apart) it publishes them through, writer `i` taking value `i`.
    inline constexpr std::size_t k_aero_vehicle_component = 0x180;
    inline constexpr std::size_t k_aero_values            = 0x2C8;
    inline constexpr std::size_t k_aero_writers           = 0x188;
    inline constexpr std::size_t k_aero_writer_stride     = 0x28;
    inline constexpr std::size_t k_aero_value_count       = 8;
    /// Active aero component vtable slot of its per-tick update, `update(component, updateInfo)`.
    inline constexpr std::size_t k_aero_slot_update = 0x160;
    /// `ProxyPropertyWriter<float>`: the value it last published.
    inline constexpr std::size_t k_float_writer_value = 0x18;

    /// Draws race vehicles, and the cameras that follow them, between simulation ticks. The game
    /// simulates at 30 Hz and, each tick, sets every vehicle's root transform and publishes its
    /// transform properties with the latest simulated pose, so with the frame rate unlocked the
    /// car moves in 30 Hz steps and the chase camera's springs, run every frame, overshoot and
    /// bounce. Each frame, once the client knows its interpolation factor and before anything
    /// draws, animates, places UI or moves a camera, this writes poses interpolated between the
    /// last two ticks to the root, both properties and the transform cache; it writes the root
    /// again after the frame-interpolation pass resets it and before the cameras update, and puts
    /// the simulated poses back before the next tick. The HUD's sway, computed every frame from
    /// the vehicle's velocity and acceleration, gets the same treatment for those two vectors.
    /// The car's particle effects (exhaust, nitrous, sparks, smoke) are placed each tick from the
    /// simulated pose; each frame their emitters are placed again from the drawn one, and the
    /// wheels' contact effects are moved to where the tick placed them on the car. Active aero
    /// (spoilers, air brakes) moves only on ticks; each frame its values are published blended
    /// between the last two ticks.
    struct VehicleInterpolationHook {};

    /// Where a vehicle was simulated on the latest tick and on the one before it.
    struct VehicleStep {
        LinearTransform latest;
        LinearTransform before;
    };

    /// The player's car's latest step while vehicles are drawn between ticks, or `std::nullopt`
    /// when they are not or the player's car is not known yet. Meant for the end of a tick, when
    /// the car is drawn from `before` towards `latest` until the next one. Main thread only.
    [[nodiscard]] auto player_vehicle_step() -> std::optional<VehicleStep>;

    /// Whether vehicles are drawn between ticks: the hook and its setting are on, and it has not
    /// stopped after a fault.
    [[nodiscard]] auto vehicles_interpolated() -> bool;
} // namespace games::nfs::rivals

namespace hooks {
    template<>
    struct HookTraits<games::nfs::rivals::VehicleInterpolationHook> {
        using Addrs        = games::game_data<games::nfs::Rivals>::ResolvedAddresses;
        using PatternField = std::optional<std::uintptr_t> Addrs::*;

        static constexpr std::string_view name = "VehicleInterpolation";

        using hard_deps = dep_list<games::nfs::rivals::SettingsOverrideHook>;
        using soft_deps = dep_list<>;

        static constexpr auto required_patterns = std::to_array<PatternField>({
            &Addrs::rvc_post_physics_update,
            &Addrs::rvc_destructor,
            &Addrs::client_tick,
            &Addrs::camera_views_post_frame_update,
            &Addrs::entity_set_transform,
            &Addrs::transform_property_assign,
            &Addrs::client_frame_factor,
            &Addrs::rvc_after_root_reset,
        });
        static constexpr auto optional_patterns = std::to_array<PatternField>({
            &Addrs::hud_sway_velocity,
            &Addrs::hud_sway_acceleration,
            &Addrs::light_component_vtable_ref,
            &Addrs::aero_component_vtable_ref,
            &Addrs::float_property_assign_call,
            &Addrs::fx_wheel_placed,
            &Addrs::effect_set_transform_ref,
            &Addrs::fx_group_update,
        });

        struct Config : config_base<Config> {
            ini_field<bool> interpolate {"FPS", "InterpolateVehicles", true};

            static constexpr std::size_t field_count = 1;
            static constexpr auto        field_ptrs  = std::tuple {&Config::interpolate};
        };

        static auto install(const Addrs &addrs) -> bool;
    };
} // namespace hooks
