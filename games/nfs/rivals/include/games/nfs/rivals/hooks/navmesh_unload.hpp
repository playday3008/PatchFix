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
    /// Navmesh manager entry: the NavPower handle of the resource added for that navmesh.
    inline constexpr std::size_t k_navmesh_entry_handle = 0x20;
    /// NavPower resource record: state (bits 24-27) and reference count (bits 0-23).
    inline constexpr std::size_t k_navpower_record_flags = 0x08;

    /// Fixes a crash in the AI's navigation after world streaming. Each streamed world section
    /// adds its navmesh to NavPower when it loads. When it unloads, the game only queues the
    /// removal: the navmesh manager hands one queued removal per update to a worker thread,
    /// which removes it later, while the section's memory, navmesh data included, is freed at
    /// once. Until then the navmesh stays in its NavPower layer, and the next time AI queries
    /// rebuild that layer, they read the freed data and crash (the removal itself reads it too).
    /// This removes the navmesh right away while its data is still loaded, as the worker would;
    /// the queued removal then finds it already removed and does nothing.
    struct NavMeshUnloadHook {};
} // namespace games::nfs::rivals

namespace hooks {
    template<>
    struct HookTraits<games::nfs::rivals::NavMeshUnloadHook> {
        using Addrs        = games::game_data<games::nfs::Rivals>::ResolvedAddresses;
        using PatternField = std::optional<std::uintptr_t> Addrs::*;

        static constexpr std::string_view name = "NavMeshUnload";

        using hard_deps = dep_list<>;
        using soft_deps = dep_list<>;

        static constexpr auto required_patterns = std::to_array<PatternField>({
            &Addrs::navmesh_unregister_queue,
            &Addrs::navpower_remove_resource,
        });
        static constexpr auto optional_patterns = std::array<PatternField, 0> {};

        using Config = empty_config;

        static auto install(const Addrs &addrs) -> bool;
    };
} // namespace hooks
