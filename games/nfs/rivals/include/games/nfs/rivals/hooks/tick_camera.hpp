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
    /// `CinebotCamera` vtable slots: `postSimUpdate(info)`, an empty stub the camera view manager
    /// calls once per sim tick, and `postFrameUpdate(info)`, which evaluates the camera's shot.
    inline constexpr std::size_t k_cinebot_slot_post_sim   = 0x78;
    inline constexpr std::size_t k_cinebot_slot_post_frame = 0x80;
    /// Camera: world transform (`LinearTransform`) and field of view.
    inline constexpr std::size_t k_camera_transform = 0x10;
    inline constexpr std::size_t k_camera_fov       = 0xB0;
    /// `CameraUpdateInfo` the views pass to `postFrameUpdate`: the time step and the frame's
    /// interpolation factor (floats), within the bytes copied to evaluate with another step.
    inline constexpr std::size_t k_camera_info_dt     = 0x00;
    inline constexpr std::size_t k_camera_info_factor = 0x04;
    inline constexpr std::size_t k_camera_info_size   = 0x20;
    /// `CinebotCamera`: active flag (byte), set on activation, and the list of its mode states
    /// (head node; the tail, the newest state, is at `+0x08`; a node holds its state at `+0x10`).
    inline constexpr std::size_t k_cinebot_active          = 0x640;
    inline constexpr std::size_t k_cinebot_modes           = 0x460;
    inline constexpr std::size_t k_cinebot_modes_tail      = 0x08;
    inline constexpr std::size_t k_cinebot_mode_node_state = 0x10;
    /// Cinebot mode state: the mode its transition leads to, and a byte set when the transition
    /// went straight from waiting to done without blending, i.e. a cut.
    inline constexpr std::size_t k_cinebot_mode_target = 0x88;
    inline constexpr std::size_t k_cinebot_mode_jumped = 0x60;
    /// Cinebot mode state: the handle of the mode its transition leads to, which the mode lookup
    /// resolves to the mode entity. The entity's data, and its `IsInsertShot` flag, set on modes
    /// that cut away from the car to a shot of their own.
    inline constexpr std::size_t k_cinebot_mode_target_handle = 0x80;
    inline constexpr std::size_t k_cinebot_mode_entity_data   = 0x28;
    inline constexpr std::size_t k_cinebot_mode_insert_shot   = 0x5E;
    /// Traced only: the size of the mode-state list, and a byte set while the newest started
    /// state is still blending.
    inline constexpr std::size_t k_cinebot_modes_size = 0x470;
    inline constexpr std::size_t k_cinebot_blending   = 0x650;
    /// Traced only. Cinebot mode state: its transition's eased progress, elapsed time and status
    /// (0 waiting, 1 blending, 2 done), and its `CinebotTransitionData`, which holds the delay,
    /// the blend time and the blend type.
    inline constexpr std::size_t k_cinebot_mode_progress    = 0x08;
    inline constexpr std::size_t k_cinebot_mode_elapsed     = 0x0C;
    inline constexpr std::size_t k_cinebot_mode_status      = 0x10;
    inline constexpr std::size_t k_cinebot_mode_transition  = 0x68;
    inline constexpr std::size_t k_cinebot_transition_delay = 0x10;
    inline constexpr std::size_t k_cinebot_transition_time  = 0x14;
    inline constexpr std::size_t k_cinebot_transition_blend = 0x20;

    /// Time between two evaluations of the race cameras: the 30 Hz they were made for.
    inline constexpr float k_camera_step = 1.0F / 30.0F;
    /// Slack for float sums of tick lengths that should add up to a whole camera step.
    inline constexpr float k_camera_slack = 1e-4F;

    /// The time step Cinebot evaluates a camera with, given the evaluation's span `dt` and the
    /// step the game clamped it to (0.033 s): `dt` when it is longer than a camera step, else the
    /// clamped step. Cinebot's chase controller estimates the car's velocity and acceleration from
    /// the clamped step, so at rates 30 does not divide, where the spans alternate between shorter
    /// and longer than a camera step, the clamped long spans made it read a permanent hard braking
    /// and lift the camera up and back. Spans of one camera step or less keep the game's clamp.
    [[nodiscard]] constexpr auto cinebot_step_dt(float dt, float clamped) -> float {
        return dt > k_camera_step + k_camera_slack ? dt : clamped;
    }

    /// When the race cameras are evaluated: on the sim tick that completes each 1/30 s of sim
    /// time, so on every tick at 30 Hz, every second tick at 60 Hz and as near as the ticks allow
    /// at other rates. Not thread-safe.
    class CameraCadence {
        float due_ {0.0F};           ///< Sim time toward the next step, carried across steps.
        float since_ {0.0F};         ///< Sim time since the latest step.
        float span_ {k_camera_step}; ///< Sim time between the last two steps.

      public:
        /// Counts a sim tick of `tick` seconds; true when the cameras are evaluated on it.
        auto on_tick(float tick) -> bool {
            due_ += tick;
            since_ += tick;
            if (due_ + k_camera_slack < k_camera_step) {
                return false;
            }
            // Below 30 Hz every tick is a step and the remainder would only grow.
            due_   = std::clamp(due_ - k_camera_step, 0.0F, std::nextafter(k_camera_step, 0.0F));
            span_  = since_;
            since_ = 0.0F;
            return true;
        }

        /// Sim time between the last two evaluations: the time step to evaluate the cameras with.
        [[nodiscard]] auto span() const -> float { return span_; }

        /// How many ticks of `tick` seconds the cameras are shown behind the latest frame time:
        /// the longest gap between two steps, so two shots always bracket the moment shown. One
        /// tick at 30 Hz and below, two at 60 Hz.
        [[nodiscard]] static auto delay_ticks(float tick) -> std::uint32_t {
            const float ticks = std::ceil((k_camera_step / tick) - k_camera_slack);
            return ticks > 1.0F ? static_cast<std::uint32_t>(ticks) : 1U;
        }
    };

    /// Where a frame is in sim ticks, for `CameraHistory::frame`: the latest sim tick plus the
    /// frame's interpolation factor, clamped to [0, 1] and taken as 1 when NaN. A `held` frame is
    /// at the end of the latest tick whatever its factor.
    [[nodiscard]] inline auto frame_ticks(std::uint64_t sim_tick, float factor, bool held)
        -> double {
        const float k = held || std::isnan(factor) ? 1.0F : std::clamp(factor, 0.0F, 1.0F);
        return static_cast<double>(sim_tick) + static_cast<double>(k);
    }

    /// Which frames show the cameras held at the end of the latest sim tick: those while the
    /// world is frozen, when the cars stand where that tick left them, and those after it until
    /// the next sim tick, so playback goes on from the held shot. Not thread-safe.
    class CameraHold {
        std::optional<std::uint64_t> tick_; ///< Sim tick the cameras were held at.

      public:
        /// For a frame at sim tick `sim_tick`, with the world `frozen` or not: whether it is held.
        auto on_frame(std::uint64_t sim_tick, bool frozen) -> bool {
            if (frozen) {
                tick_ = sim_tick;
                return true;
            }
            if (tick_ == sim_tick) {
                return true;
            }
            tick_.reset();
            return false;
        }
    };

    /// Runs the race cameras at the 30 Hz they were made for. Cinebot, the camera system behind the
    /// chase camera, evaluates its shot every frame, and much of it steps once per evaluation
    /// rather than with elapsed time: its shakes draw random offsets and kicks, and it estimates
    /// the car's acceleration from the last four evaluations. With the frame rate unlocked the
    /// camera shook several times faster and its push-back and field of view wobbled at 30 Hz. This
    /// evaluates each Cinebot camera 30 times a second of sim time instead, from the camera's own
    /// post-sim update on the ticks `CameraCadence` picks and with the sim time since its last
    /// evaluation, so a faster simulation does not shake it faster either. Each frame shows it
    /// blended between its shots as of a fixed delay behind the frame, the way vehicles are drawn
    /// between their last two poses; the delay is the longest gap between two evaluations, so at
    /// rates 30 does not divide the camera neither waits for a late shot nor skips ahead. While
    /// vehicles are not drawn between ticks it shows its latest shot.
    /// Activation, jumps and view switches are shown without blending; a mode change the game marks
    /// as unblended only counts as a switch when it moves or turns the camera off its path, since
    /// many leave it where it was. A cut shot was taken of the car where the tick left it, ahead of
    /// where the car is drawn, so unless the new mode is an insert shot of its own the cut starts
    /// from the shot carried back with the car. Between a tick and the next frame's blend the
    /// camera keeps the shot on screen. While the pause freezes the world, each camera holds what
    /// it shows at the end of the latest tick, as the cars stand where that tick left them, and
    /// goes on from there with the next tick.
    struct TickCameraHook {};

    /// Writes the camera events recorded while tracing to the log and starts over. Called with
    /// the F10 frame dump.
    void dump_camera_events();
} // namespace games::nfs::rivals

namespace hooks {
    template<>
    struct HookTraits<games::nfs::rivals::TickCameraHook> {
        using Addrs        = games::game_data<games::nfs::Rivals>::ResolvedAddresses;
        using PatternField = std::optional<std::uintptr_t> Addrs::*;

        static constexpr std::string_view name = "TickCamera";

        using hard_deps = dep_list<games::nfs::rivals::SettingsOverrideHook>;
        using soft_deps = dep_list<>;

        static constexpr auto required_patterns = std::to_array<PatternField>({
            &Addrs::cinebot_vtable_ref,
            &Addrs::cinebot_destructor,
            &Addrs::cinebot_post_frame,
            &Addrs::camera_views_post_sim_jump,
        });
        static constexpr auto optional_patterns = std::to_array<PatternField>({
            &Addrs::cinebot_find_mode,
            &Addrs::cinebot_step_clamped,
        });

        using Config = empty_config;

        static auto install(const Addrs &addrs) -> bool;
    };
} // namespace hooks
