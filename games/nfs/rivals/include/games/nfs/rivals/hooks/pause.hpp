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

namespace games::nfs::rivals {
    /// Main object: paused flag (byte). While set, the main update gives the simulation timer a
    /// time scale of 0, so neither the client nor the local server ticks, and the client takes its
    /// no-tick path that keeps UI and input running.
    inline constexpr std::size_t k_main_paused = 0x22;
    /// Main object: local server (pointer), null when the game is a client of another host.
    inline constexpr std::size_t k_main_server = 0x50;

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

    /// Decides the writes to the engine's paused flag so the plugin only ever clears a pause it
    /// set, and never fights the engine. Not thread-safe.
    class PauseLatch {
        bool holding_ {false};   ///< Whether the plugin currently owns the paused flag.
        bool want_prev_ {false}; ///< `want` on the previous update.

      public:
        /// The value to write to the flag this frame, or `std::nullopt` for no write, given
        /// whether pause is `want`ed and the flag's current value. Pause is taken when `want`
        /// turns true and released when it turns false. If the engine clears the flag while the
        /// plugin holds it (it does so on level unload, which the pause menu can start), the
        /// plugin gives the pause up and takes it again only when `want` next turns true, so a
        /// load started from the menu is never frozen.
        [[nodiscard]] auto update(bool want, bool engine_flag) -> std::optional<bool> {
            const bool rising = want && !want_prev_;
            want_prev_        = want;
            if (rising) {
                holding_ = true;
                return engine_flag ? std::nullopt : std::optional(true);
            }
            if (!holding_) {
                return std::nullopt;
            }
            if (!engine_flag) {
                holding_ = false;
                return std::nullopt;
            }
            if (!want) {
                holding_ = false;
                return false;
            }
            return std::nullopt;
        }
    };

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
        });
        static constexpr auto optional_patterns = std::array<PatternField, 0> {};

        struct Config : config_base<Config> {
            ini_field<bool> pause_in_menu {"Gameplay", "PauseInMenu", false};

            static constexpr std::size_t field_count = 1;
            static constexpr auto        field_ptrs  = std::tuple {&Config::pause_in_menu};
        };

        static auto install(const Addrs &addrs) -> bool;
    };
} // namespace hooks
