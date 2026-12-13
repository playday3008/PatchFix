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

namespace games::nfs::rivals {
    /// `DelayEntity`: events it has queued and not yet sent (byte).
    inline constexpr std::size_t k_delay_entity_pending = 0x30;
    /// Entity: flags; bit 0 selects the realm, and with it the `DelayEntity` updater.
    inline constexpr std::size_t k_entity_flags = 0x18;

    /// Fixes a crash when the free-roam menu is opened and closed quickly, seen during pursuits.
    /// A `DelayEntity` forwards each event it gets after a delay: it queues the event, with a
    /// pointer to itself, on a shared updater that counts the delay down every tick. When the
    /// entity is torn down, it only takes its queued events back if its Delay reads above 0 at
    /// that moment; otherwise they stay queued, and when their delay runs out the updater sends
    /// them through the freed entity. This takes every queued event of a torn-down `DelayEntity`
    /// back, whatever its Delay reads.
    struct DelayedEventsHook {};
} // namespace games::nfs::rivals

namespace hooks {
    template<>
    struct HookTraits<games::nfs::rivals::DelayedEventsHook> {
        using Addrs        = games::game_data<games::nfs::Rivals>::ResolvedAddresses;
        using PatternField = std::optional<std::uintptr_t> Addrs::*;

        static constexpr std::string_view name = "DelayedEvents";

        using hard_deps = dep_list<>;
        using soft_deps = dep_list<>;

        static constexpr auto required_patterns = std::to_array<PatternField>({
            &Addrs::delay_entity_teardown,
            &Addrs::delay_entity_cancel,
        });
        static constexpr auto optional_patterns = std::array<PatternField, 0> {};

        using Config = empty_config;

        static auto install(const Addrs &addrs) -> bool;
    };
} // namespace hooks
