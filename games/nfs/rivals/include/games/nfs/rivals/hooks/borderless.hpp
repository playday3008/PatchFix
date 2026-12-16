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
    /// Renderer: its `DxDisplaySettings`, registered as `RenderDevice`.
    inline constexpr std::size_t k_renderer_display_settings = 0x78;
    /// `DxDisplaySettings.Fullscreen` (bool): exclusive fullscreen. Each frame the renderer
    /// enters it while this is set and the window is active, and leaves it otherwise. Written by
    /// the options menu, Alt+Enter and the profile load; saved to the profile.
    inline constexpr std::size_t k_display_fullscreen = 0x71;
    /// `DxDisplaySettings.FullscreenWidth` and `FullscreenHeight` (u32): the resolution the
    /// player chose in the options menu.
    inline constexpr std::size_t k_display_fullscreen_width  = 0x2C;
    inline constexpr std::size_t k_display_fullscreen_height = 0x28;

    /// Whether a proposed window position change only moves the window, so the borderless window
    /// follows it to the monitor it lands on: it moves (`no_move` clear) and keeps the window's
    /// size, by `no_size` or a proposed `cx` by `cy` equal to the current size. A resize is the
    /// game's own, which also puts the window at (0, 0) on a resolution change, and keeps the
    /// window on its current monitor.
    [[nodiscard]] constexpr auto borderless_follows_move(
        bool no_move, bool no_size, int cx, int cy, int current_cx, int current_cy) -> bool {
        return !no_move && (no_size || (cx == current_cx && cy == current_cy));
    }

    /// Shows the game in a borderless window covering its monitor instead of exclusive
    /// fullscreen. The renderer is kept out of exclusive mode, with the profile still saving the
    /// player's own fullscreen choice, and the game window loses its frame and is pinned to the
    /// monitor whenever anything moves or resizes it. In windowed mode the back buffer follows the
    /// window, so the game renders at the monitor's resolution; the process is made DPI aware at
    /// startup so that this is the native resolution on scaled Windows desktops.
    struct BorderlessHook {};
} // namespace games::nfs::rivals

namespace hooks {
    template<>
    struct HookTraits<games::nfs::rivals::BorderlessHook> {
        using Addrs        = games::game_data<games::nfs::Rivals>::ResolvedAddresses;
        using PatternField = std::optional<std::uintptr_t> Addrs::*;

        static constexpr std::string_view name = "Borderless";

        using hard_deps = dep_list<>;
        using soft_deps = dep_list<>;

        static constexpr auto required_patterns = std::to_array<PatternField>({
            &Addrs::base_wndproc,
            &Addrs::renderer_present,
            &Addrs::profile_save_fullscreen,
        });
        static constexpr auto optional_patterns = std::to_array<PatternField>({
            &Addrs::renderer_set_fullscreen,
        });

        struct Config : config_base<Config> {
            ini_field<bool> borderless {"Display", "Borderless", false};

            static constexpr std::size_t field_count = 1;
            static constexpr auto        field_ptrs  = std::tuple {&Config::borderless};
        };

        static auto install(const Addrs &addrs) -> bool;
        static void on_reload(const Config &cfg);
        static void on_disable();
    };
} // namespace hooks
