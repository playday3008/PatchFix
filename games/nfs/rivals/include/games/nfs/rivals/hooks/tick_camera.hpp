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
#include "games/nfs/rivals/hooks/settings_override.hpp"

namespace games::nfs::rivals {
    /// `CinebotCamera` vtable slots: `postSimUpdate(info)`, an empty stub the camera view manager
    /// calls once per sim tick, and `postFrameUpdate(info)`, which evaluates the camera's shot.
    inline constexpr std::size_t k_cinebot_slot_post_sim   = 0x78;
    inline constexpr std::size_t k_cinebot_slot_post_frame = 0x80;
    /// Camera: world transform (`LinearTransform`) and field of view.
    inline constexpr std::size_t k_camera_transform = 0x10;
    inline constexpr std::size_t k_camera_fov       = 0xB0;
    /// `CameraUpdateInfo` the views pass to `postFrameUpdate`: the frame's interpolation factor.
    inline constexpr std::size_t k_camera_info_factor = 0x04;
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

    /// Runs the race cameras at the simulation's rate. Cinebot, the camera system behind the chase
    /// camera, evaluates its shot every frame, and much of it steps once per evaluation rather than
    /// with elapsed time: its shakes draw random offsets and kicks, and it estimates the car's
    /// acceleration from the last four evaluations. With the frame rate unlocked the camera shook
    /// several times faster and its push-back and field of view wobbled at 30 Hz. This evaluates
    /// each Cinebot camera once per sim tick instead, from the camera's own post-sim update, and
    /// each frame shows it between its last two shots, the way vehicles are drawn between their
    /// last two poses. Activation, jumps and view switches are shown without blending; a mode
    /// change the game marks as unblended only counts as a switch when it moves or turns the
    /// camera off its path, since many leave it where it was. A cut shot was taken of the car where
    /// the tick left it, ahead of where the car is drawn, so unless the new mode is an insert shot
    /// of its own the cut starts from the shot carried back with the car. Between a tick and the
    /// next frame's blend the camera keeps the shot on screen.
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
        });

        using Config = empty_config;

        static auto install(const Addrs &addrs) -> bool;
    };
} // namespace hooks
