#pragma once

#include <cstdint>

#include <array>
#include <optional>
#include <string_view>

#include "core/hooks/registry/config_base.hpp"
#include "core/hooks/registry/dep_list.hpp"
#include "core/hooks/registry/hook_traits.hpp"

#include "games/nfs/rivals/game_data.hpp"

namespace games::nfs::rivals {
    /// Fixes the title screen hanging when a video ends. Each frame the main thread's UI update
    /// polls the movie player of every UI movie slot, taking the player's critical section. A
    /// finished video is stopped from the render job, which on a worker thread still draws the
    /// previous frame while the main thread updates the next one: the stop closes the player,
    /// deletes its critical section and frees it. When the main thread was already waiting on
    /// that critical section, Wine loses its wakeup and the main thread waits forever (on Windows
    /// it reads freed memory instead). The faster the frame rate, the likelier the overlap. Every
    /// stop holds the renderer's device lock (`DxThreadOwnershipCs`), so the poll now holds it too
    /// while a player exists, and so sees either a live player throughout or none.
    struct MoviePlayerLockHook {};

    /// Logs the movie player the main thread's UI movie poll is using, if any, with the state of
    /// its critical section and of the device lock's. Called by the trace watchdog when the main
    /// update stalls.
    void log_movie_poll_state();
} // namespace games::nfs::rivals

namespace hooks {
    template<>
    struct HookTraits<games::nfs::rivals::MoviePlayerLockHook> {
        using Addrs        = games::game_data<games::nfs::Rivals>::ResolvedAddresses;
        using PatternField = std::optional<std::uintptr_t> Addrs::*;

        static constexpr std::string_view name = "MoviePlayerLock";

        using hard_deps = dep_list<>;
        using soft_deps = dep_list<>;

        static constexpr auto required_patterns = std::to_array<PatternField>({
            &Addrs::movie_poll_player,
            &Addrs::movie_poll_exit,
            &Addrs::render_dispatch,
        });
        static constexpr auto optional_patterns = std::to_array<PatternField>({
            &Addrs::movie_stop,
            &Addrs::movie_player_free,
        });

        using Config = empty_config;

        static auto install(const Addrs &addrs) -> bool;
    };
} // namespace hooks
