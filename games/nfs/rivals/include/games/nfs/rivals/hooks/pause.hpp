#pragma once

#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "core/hooks/registry/config_base.hpp"
#include "core/hooks/registry/dep_list.hpp"
#include "core/hooks/registry/hook_traits.hpp"
#include "core/hooks/registry/ini_field.hpp"

#include "games/nfs/rivals/game_data.hpp"

namespace games::nfs::rivals {
    /// Main object: paused flag (byte). While set, the main update gives the simulation timer a
    /// time scale of 0, which stops every tick and the UI's own updates with them.
    inline constexpr std::size_t k_main_paused = 0x22;
    /// Main object: local server (pointer), null when the game is a client of another host.
    inline constexpr std::size_t k_main_server = 0x50;
    /// Local server: its player manager, whose players (8-byte entries) run from `+0x3A90` to
    /// `+0x3A98`.
    inline constexpr std::size_t k_server_player_manager = 0x90;
    inline constexpr std::size_t k_players_begin         = 0x3A90;
    inline constexpr std::size_t k_players_end           = 0x3A98;
    /// Local server: its simulation timer, whose first dword counts the server's ticks.
    inline constexpr std::size_t k_server_timer = 0xF0;
    /// Physics world: its `HavokPhysicsManager`. The client's world is held in a global.
    inline constexpr std::size_t k_world_physics_manager = 0x50;
    /// Rumble manager's clear: offset of its `ret`.
    inline constexpr std::size_t k_rumble_clear_ret = 0xC2;
    /// Entity update pass: its realm (0 = client), as an `int`.
    inline constexpr std::size_t k_update_pass_realm = 0xEC;
    /// Update info: the pass being run.
    inline constexpr std::size_t k_update_info_pass = 0x14;
    /// Entity updater: its class name, or its type info whose first field is the name.
    inline constexpr std::size_t k_updater_name = 0x08;
    /// `StopWatchEntity` updater: its running instances (pointers, `+0x18` to `+0x20`); an
    /// instance's elapsed time is at `+0x30`.
    inline constexpr std::size_t k_stopwatch_instances_begin = 0x18;
    inline constexpr std::size_t k_stopwatch_instances_end   = 0x20;
    inline constexpr std::size_t k_stopwatch_elapsed         = 0x30;
    /// Entity update dispatcher: how far past the hooked instructions the prepare and update
    /// calls return.
    inline constexpr std::size_t k_prepare_call_return = 0x0D;
    inline constexpr std::size_t k_update_call_return  = 0x0B;
    /// Audio mixer: its mix group table (entries `stride` apart, as a 32-bit value; the root
    /// first, then `count` more), and a group's index, parent index and, as far as known, name.
    inline constexpr std::size_t k_mixer_groups       = 0x16F0;
    inline constexpr std::size_t k_mixer_group_stride = 0x16F8;
    inline constexpr std::size_t k_mixer_group_count  = 0x1700;
    inline constexpr std::size_t k_mix_group_name     = 0x10;
    inline constexpr std::size_t k_mix_group_index    = 0x20;
    inline constexpr std::size_t k_mix_group_parent   = 0x22;

    /// `ClientUIMenuRootWidgetEntity`, the in-game tabbed menu (map, settings) shown both as the
    /// free-roam pause menu and in hideouts: its entity data, shown flag, tab index and current
    /// submenu. The game keeps the live one in a global, set while the menu exists.
    inline constexpr std::size_t k_menu_root_data    = 0x28;
    inline constexpr std::size_t k_widget_shown      = 0x128;
    inline constexpr std::size_t k_menu_root_tab     = 0x1C0;
    inline constexpr std::size_t k_menu_root_submenu = 0x1C8;
    /// `UIMenuRootWidgetEntityData::IsInGarage` (bool): the hideout's menu rather than the pause
    /// menu.
    inline constexpr std::size_t k_menu_data_in_garage = 0xC0;

    /// Client network time: the client context's peer manager (`[[context+68h]+38h]`), and its
    /// stopwatch. The server's peer manager is `[server+68h]`, with its stopwatch at the same
    /// offset. A stopwatch counts `QueryPerformanceCounter` time from its last read at `+0x00`,
    /// with the total in seconds at `+0x18` (double).
    inline constexpr std::size_t k_context_peers   = 0x68;
    inline constexpr std::size_t k_client_peer     = 0x38;
    inline constexpr std::size_t k_peer_stopwatch  = 0xA8;
    inline constexpr std::size_t k_stopwatch_total = 0x18;
    /// Particle emitter manager: the time scale every emitter update multiplies its frame time
    /// by (float, 1 unless changed); a frame time of 0 or less skips the update altogether.
    inline constexpr std::size_t k_emitter_time_scale = 0x3A18;
    /// Ginsu player: channels (byte), whether it has engine data (byte) and the samples asked for
    /// this block (`int`); render context: the output buffer (data at `+0x08`, channel stride in
    /// floats as a `uint16` at `+0x12`), and the samples and the sample rate the render produced.
    inline constexpr std::size_t k_ginsu_channels      = 0x52;
    inline constexpr std::size_t k_ginsu_has_data      = 0x88;
    inline constexpr std::size_t k_ginsu_sample_rate   = 0x210;
    inline constexpr std::size_t k_render_output       = 0xC490;
    inline constexpr std::size_t k_render_samples      = 0xC4B4;
    inline constexpr std::size_t k_render_sample_rate  = 0xC4B8;
    inline constexpr std::size_t k_audio_buffer_data   = 0x08;
    inline constexpr std::size_t k_audio_buffer_stride = 0x12;
    inline constexpr std::size_t k_ginsu_early_return  = 0x0B;

    /// Client entity updaters skipped while the world is frozen: countdown timers, distant cars'
    /// simplified movement, AI driving and map markers, tire sounds and marks, and the time of
    /// day. Everything else, the menu's updaters and generic logic among them, keeps running.
    inline constexpr auto k_frozen_updaters = std::to_array<std::string_view>({
        "StopWatchEntity",
        "ClientGameModeDnfHandlerBaseEntity",
        "ClientVehicleLodSystemEntity",
        "PhysicsTimeslicedUpdater",
        "VehicleAutomationEntity",
        "ClientRaceSoundEntity",
        "ClientWheelHitGroundEntity",
        "ContactTrailManagerEntity",
        "ClientTimeOfDayGlobalTimeEntity",
        "ClientTimeOfDayManagerEntity",
        "ClientParticipantMap",
    });

    /// Whether the updater of class `name` is skipped while the world is frozen.
    [[nodiscard]] inline auto pause_skips_updater(std::string_view name) -> bool {
        return std::ranges::find(k_frozen_updaters, name) != k_frozen_updaters.end();
    }

    /// The words of a name, lowercased: split at characters other than letters and digits and at
    /// changes of case, so "UIMenus" is "ui" and "menus".
    [[nodiscard]] inline auto name_words(std::string_view name) -> std::vector<std::string> {
        const auto is_upper = [](char c) -> bool {
            return c >= 'A' && c <= 'Z';
        };
        const auto is_alnum = [&is_upper](char c) -> bool {
            return is_upper(c) || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
        };
        std::vector<std::string> words(1);
        for (std::size_t i = 0; i < name.size(); ++i) {
            const char c = name.at(i);
            if (!is_alnum(c)) {
                if (!words.back().empty()) {
                    words.emplace_back();
                }
                continue;
            }
            // A word starts at an upper-case letter after a lower-case one, and at the last
            // upper-case letter of a run that a lower-case letter follows.
            const char prev        = i > 0 ? name.at(i - 1) : '\0';
            const char next        = i + 1 < name.size() ? name.at(i + 1) : '\0';
            const bool after_lower = is_alnum(prev) && !is_upper(prev);
            const bool run_end     = is_upper(prev) && is_alnum(next) && !is_upper(next);
            if (is_upper(c) && (after_lower || run_end) && !words.back().empty()) {
                words.emplace_back();
            }
            words.back().push_back(is_upper(c) ? static_cast<char>(c - 'A' + 'a') : c);
        }
        return words;
    }

    /// Whether the audio mix group `name` keeps playing while the world is frozen: menu, HUD and
    /// music groups. A name matches when its words, run together, contain "frontend", "menu" or
    /// "music", or one of them is "ui", "hud" or "fe".
    [[nodiscard]] inline auto mix_group_plays_while_paused(std::string_view name) -> bool {
        const auto  words = name_words(name);
        std::string joined;
        for (const auto &word : words) {
            joined += word;
        }
        for (const std::string_view part : {"frontend", "menu", "music"}) {
            if (joined.contains(part)) {
                return true;
            }
        }
        return std::ranges::any_of(words, [](const std::string &word) -> bool {
            return word == "ui" || word == "hud" || word == "fe";
        });
    }

    /// Main object seen by the pause hook on its last frame, or 0 before its first.
    [[nodiscard]] auto last_main() -> std::uintptr_t;

    /// Main updates the pause hook has seen; it advances once per frame while the game runs.
    [[nodiscard]] auto main_frame_count() -> std::uint64_t;

    /// Thread that runs the main update, as seen by the pause hook, or 0 before its first frame.
    [[nodiscard]] auto main_thread_id() -> std::uint32_t;

    /// Records the menu root global, from the `mov [menuRoot], 0` 0x10 bytes past
    /// `menu_root_clear`. Every hook that reads the menu calls it at install; repeat calls are
    /// fine.
    void resolve_menu_root(std::uintptr_t menu_root_clear);

    /// The live in-game menu root widget, or 0 when no menu is open or the global is unknown.
    [[nodiscard]] auto menu_root() -> std::uintptr_t;

    /// Whether the free-roam pause menu is open: the menu root exists, is shown and is not the
    /// hideout's menu.
    [[nodiscard]] auto pause_menu_open() -> bool;

    /// Whether the pause hook has frozen the world this frame.
    [[nodiscard]] auto world_frozen() -> bool;

    /// Freezes the world while the free-roam pause menu is open, in a game hosted here with no
    /// other player. Pausing the whole simulation also stops the menu, whose entities update in
    /// the same passes, so the client keeps ticking and runs the menu as usual, and two things
    /// are frozen instead. The local server (spawning, heat, pursuit timers) takes the path the
    /// engine takes while the player is not ready yet, with no time passing and no ticks. The
    /// client's physics world, which steps every car, takes the engine's own path for physics
    /// switched off. The client's and the server's network clocks, which race times and pursuit
    /// tech run on, stand still. Particles slow to a standstill, engine sounds go silent,
    /// controller rumble is stopped, and the race cameras hold their last shot.
    struct PauseHook {};
} // namespace games::nfs::rivals

namespace hooks {
    template<>
    struct HookTraits<games::nfs::rivals::PauseHook> {
        using Addrs        = games::game_data<games::nfs::Rivals>::ResolvedAddresses;
        using PatternField = std::optional<std::uintptr_t> Addrs::*;

        static constexpr std::string_view name = "Pause";

        using hard_deps = dep_list<>;
        using soft_deps = dep_list<>;

        static constexpr auto required_patterns = std::to_array<PatternField>({
            &Addrs::main_pause_scale,
            &Addrs::menu_root_clear,
            &Addrs::server_update_time,
            &Addrs::physics_enable_check,
            &Addrs::client_physics_world_ref,
        });
        static constexpr auto optional_patterns = std::to_array<PatternField>({
            &Addrs::rumble_update,
            &Addrs::rumble_clear,
            &Addrs::entity_update_call,
            &Addrs::entity_prepare_call,
            &Addrs::audio_mixer_ref,
            &Addrs::mix_group_pause,
            &Addrs::stopwatch_update,
            &Addrs::stopwatch_advance,
            &Addrs::client_clock_ref,
            &Addrs::server_clock_ref,
            &Addrs::emitter_manager_ref,
            &Addrs::ginsu_render_active,
        });

        struct Config : config_base<Config> {
            ini_field<bool> pause_in_menu {"Gameplay", "PauseInMenu", false};

            static constexpr std::size_t field_count = 1;
            static constexpr auto        field_ptrs  = std::tuple {&Config::pause_in_menu};
        };

        static auto install(const Addrs &addrs) -> bool;
    };
} // namespace hooks
