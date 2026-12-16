#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

#include "core/hooks/registry/config_base.hpp"
#include "core/hooks/registry/dep_list.hpp"
#include "core/hooks/registry/hook_traits.hpp"
#include "core/hooks/registry/ini_field.hpp"
#include "core/hooks/registry/parsers.hpp"

#include "games/nfs/rivals/game_data.hpp"

namespace games::nfs::rivals {
    /// How `[Display] VSync` treats the game's VSync setting.
    enum class VSyncMode : std::uint8_t {
        Game, ///< Leave the game's own setting alone.
        On,   ///< Force VSync on.
        Off,  ///< Force VSync off.
        _count,
    };

    /// `ClientSettings.VisualFrameInterpolation` (bool): selects the engine's variable frame rate
    /// mode, where the simulation keeps its fixed tick rate and frames are interpolated between
    /// ticks.
    inline constexpr std::size_t k_client_visual_frame_interpolation = 0xCA;
    /// `GameTimeSettings.ForceSimRate` (u32): simulation ticks per second, read once when the
    /// game starts; 30 unless a `-GameTime.ForceSimRate` launch option sets it.
    inline constexpr std::size_t k_gametime_force_sim_rate = 0x30;
    /// `GameTimeSettings.EnableSinglePlayerFixedTick` (bool): with `ForceSinglePlayerFixedTick`,
    /// which the client sets when a single-player level starts, caps a frame's time step at one
    /// tick.
    inline constexpr std::size_t k_gametime_single_player_fixed_tick = 0x56;
    /// `GameTimeSettings.ClampTicks` (i32): most simulation ticks the engine runs in one frame;
    /// ticks due beyond it are dropped, so a frame slower than that slows the game. 1 in the
    /// shipped data.
    inline constexpr std::size_t k_gametime_clamp_ticks = 0x44;
    /// `GameTimeSettings.MaxVariableFps` (float): frame cap in that mode; below 1 is uncapped.
    inline constexpr std::size_t k_gametime_max_variable_fps = 0x34;
    /// `GameTimeSettings.MaxInactiveVariableFps` (float): frame cap in that mode while the window
    /// is minimized or hidden, when above 0; the plugin extends this to an unfocused window.
    inline constexpr std::size_t k_gametime_max_inactive_variable_fps = 0x38;
    /// `DxDisplaySettings.VSyncEnable` (bool), registered as `RenderDevice`; read on every Present.
    inline constexpr std::size_t k_renderdevice_vsync_enable = 0x72;
    /// `AntSettings.InterpolatePoses` (bool): blend animation poses between the last two ticks on
    /// frames between them, so animated characters such as the driver move like the interpolated
    /// cars; turned on while unlocked.
    inline constexpr std::size_t k_ant_interpolate_poses = 0x47;

    /// Simulation tick rate the game was made for, and the one assumed until the real one is known.
    inline constexpr std::uint32_t k_default_sim_rate = 30;
    /// Highest tick rate taken as real; anything above is a garbled setting.
    inline constexpr std::uint32_t k_max_sim_rate = 1000;

    /// Length in seconds of a simulation tick at `rate` ticks per second, or of a 30 Hz tick when
    /// `rate` is 0 or implausibly high.
    [[nodiscard]] constexpr auto tick_length(std::uint32_t rate) -> float {
        if (rate == 0 || rate > k_max_sim_rate) {
            rate = k_default_sim_rate;
        }
        return 1.0F / static_cast<float>(rate);
    }

    /// Lowest frame rate at which the simulation still runs at full speed with SimCatchUp.
    inline constexpr std::uint32_t k_catch_up_min_fps = 15;

    /// `ClampTicks` that lets the simulation at `rate` ticks per second keep up down to
    /// `k_catch_up_min_fps`, taking `rate` as 30 when `tick_length` would.
    [[nodiscard]] constexpr auto catch_up_ticks(std::uint32_t rate) -> std::int32_t {
        if (rate == 0 || rate > k_max_sim_rate) {
            rate = k_default_sim_rate;
        }
        return static_cast<std::int32_t>((rate + k_catch_up_min_fps - 1) / k_catch_up_min_fps);
    }

    /// Length in seconds of the running game's simulation tick, at the `ForceSimRate` of the
    /// game's first `GameTimeSettings` apply; a 30 Hz tick before it. Needs SettingsOverride
    /// installed.
    [[nodiscard]] auto sim_tick_length() -> float;

    /// Applies the overrides again to every settings object the game has registered, for a hook
    /// whose state they depend on and that installs after SettingsOverride.
    void reapply_settings();

    /// Frame cap to write for an INI cap: `cap` when it is finite and at least 1, otherwise 0,
    /// which the engine treats as uncapped. NaN and infinities never reach the engine.
    [[nodiscard]] inline auto frame_cap_value(float cap) -> float {
        return std::isfinite(cap) && cap >= 1.0F ? cap : 0.0F;
    }

    /// VSync value to force for `mode`, or `std::nullopt` to leave the game's own.
    [[nodiscard]] constexpr auto vsync_value(VSyncMode mode) -> std::optional<bool> {
        switch (mode) {
            case VSyncMode::On:
                return true;
            case VSyncMode::Off:
                return false;
            case VSyncMode::Game:
            case VSyncMode::_count:
            default:
                return std::nullopt;
        }
    }

    /// One engine setting the plugin may override, remembering the game's own value so it can be
    /// put back. The game rewrites settings from Lua at startup, after the profile loads and on
    /// every options Apply, and leaves a field alone when its Lua table lacks it; a value that
    /// differs from the last one the plugin wrote is therefore the game's. Not thread-safe.
    template<typename T>
    class TrackedSetting {
        std::optional<T> game_; ///< Game's own value, once seen.
        std::optional<T> ours_; ///< Value the plugin last wrote, while it holds the field.

      public:
        /// Records `current` as the game's value unless it is the value the plugin last wrote.
        void observe(T current) {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wfloat-equal"
            if (!ours_ || current != *ours_) {
                game_ = current;
                ours_.reset();
            }
#pragma clang diagnostic pop
        }

        /// Writes `want` to `field`, or puts the game's value back when `want` is empty and the
        /// plugin holds the field. Observes `field` first.
        void apply(T &field, std::optional<T> want) {
            observe(field);
            if (want) {
                field = *want;
                ours_ = *want;
            } else if (ours_ && game_) {
                field = *game_;
                ours_.reset();
            }
        }

        /// Records `value` as the game's, from a hook on the game's own write rather than from
        /// the field, so that a write equal to the plugin's value still counts. The plugin keeps
        /// holding the field.
        void record(T value) { game_ = value; }

        /// Puts the game's value back into `field` when the plugin holds it, and lets go of it.
        /// Called before the game rewrites its settings, so that what is read afterwards is what
        /// the game wrote, even when it equals the plugin's value.
        void release(T &field) {
            if (ours_ && game_) {
                field = *game_;
            }
            ours_.reset();
        }

        /// The game's own value, once seen.
        [[nodiscard]] auto game() const -> std::optional<T> { return game_; }
    };

    /// Overrides the game's settings objects each time the game applies them, so the options menu
    /// and the user profile cannot undo the plugin's values: the variable frame rate mode, pose
    /// blending, the frame caps (also while the window is unfocused), VSync, and with SimRate's
    /// `[FPS] SimCatchUp` the engine's `ClampTicks` and the single-player one-tick cap. The game's
    /// own values are kept and given back when a setting, or this hook, is turned off while the
    /// game runs. The hooks that act only while the frame rate is unlocked depend on this one.
    struct SettingsOverrideHook {};
} // namespace games::nfs::rivals

namespace hooks {
    /// Accepts `game`, `on` and `off` in any case, or an index below `VSyncMode::_count`; anything
    /// else yields `VSyncMode::Game`.
    template<>
    struct default_parser<games::nfs::rivals::VSyncMode> {
        [[maybe_unused]] static auto operator()(const std::string &s)
            -> games::nfs::rivals::VSyncMode {
            using games::nfs::rivals::VSyncMode;
            constexpr auto table = std::to_array<std::pair<std::string_view, VSyncMode>>({
                {"game", VSyncMode::Game},
                {"on", VSyncMode::On},
                {"off", VSyncMode::Off},
            });
            return detail::parse_enum(s, table, VSyncMode::Game);
        }
    };

    template<>
    struct HookTraits<games::nfs::rivals::SettingsOverrideHook> {
        using Addrs        = games::game_data<games::nfs::Rivals>::ResolvedAddresses;
        using PatternField = std::optional<std::uintptr_t> Addrs::*;

        static constexpr std::string_view name = "SettingsOverride";

        using hard_deps = dep_list<>;
        using soft_deps = dep_list<>;

        static constexpr auto required_patterns = std::to_array<PatternField>({
            &Addrs::settings_apply_typed,
            &Addrs::client_settings_ref,
            &Addrs::gametime_settings_ref,
            &Addrs::renderdevice_settings_ref,
        });
        static constexpr auto optional_patterns = std::to_array<PatternField>({
            &Addrs::ant_settings_ref,
            &Addrs::frame_limit_active,
            &Addrs::window_focused,
        });

        struct Config : config_base<Config> {
            ini_field<bool>  unlock {"FPS", "Unlock", true};
            ini_field<float> frame_cap {"FPS", "FrameCap", 0.0F};
            ini_field<float> background_cap {"FPS", "BackgroundFrameCap", 10.0F};
            ini_field<games::nfs::rivals::VSyncMode> vsync {
                "Display", "VSync", games::nfs::rivals::VSyncMode::Game};

            static constexpr std::size_t field_count = 4;
            static constexpr auto        field_ptrs  = std::tuple {
                &Config::unlock, &Config::frame_cap, &Config::background_cap, &Config::vsync};
        };

        static auto install(const Addrs &addrs) -> bool;
        static void on_reload(const Config &cfg);
        static void on_disable();
    };
} // namespace hooks
