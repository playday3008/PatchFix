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
#include "games/nfs/rivals/hooks/pause.hpp"

namespace games::nfs::rivals {
    /// Logs every UI message as it is dispatched (at most four lines a second per type), every
    /// other message type the first time it is dispatched, the main object's local server about
    /// once a second, the in-game menu root's state when it changes, every UI widget shown or
    /// hidden and every menu tab selected, to find how the pause menu announces itself; also
    /// logs the UI movie poll's lock state and writes a minidump of every thread when the main
    /// update stalls, and logs a NavPower area entry whose object is no longer committed just
    /// before the game reads it. Off by default; research only.
    struct TraceHook {};

    /// Whether `size` bytes at `addr` lie in one committed, readable region. For research logging
    /// that may read freed memory.
    [[nodiscard]] auto readable(std::uintptr_t addr, std::size_t size) -> bool;
} // namespace games::nfs::rivals

namespace hooks {
    template<>
    struct HookTraits<games::nfs::rivals::TraceHook> {
        using Addrs        = games::game_data<games::nfs::Rivals>::ResolvedAddresses;
        using PatternField = std::optional<std::uintptr_t> Addrs::*;

        static constexpr std::string_view name = "Trace";

        using hard_deps = dep_list<>;
        using soft_deps = dep_list<games::nfs::rivals::PauseHook>;

        static constexpr auto required_patterns = std::to_array<PatternField>({
            &Addrs::message_dispatch,
            &Addrs::menu_root_clear,
            &Addrs::widget_set_shown,
            &Addrs::menu_select_tab,
        });
        static constexpr auto optional_patterns = std::to_array<PatternField>({
            &Addrs::area_entry_load,
        });

        struct Config : config_base<Config> {
            ini_field<bool> trace {"Debug", "Trace", false};

            static constexpr std::size_t field_count = 1;
            static constexpr auto        field_ptrs  = std::tuple {&Config::trace};
        };

        static auto install(const Addrs &addrs) -> bool;
    };
} // namespace hooks
