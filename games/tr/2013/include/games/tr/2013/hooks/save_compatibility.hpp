#pragma once

#include <cstdint>

#include <array>
#include <optional>
#include <string_view>

#include "core/hooks/registry/config_base.hpp"
#include "core/hooks/registry/dep_list.hpp"
#include "core/hooks/registry/hook_traits.hpp"

#include "games/tr/2013/game_data.hpp"

namespace games::tr::tr2013 {
    struct SaveCompatibilityHook {};

    constexpr std::uint32_t k_slot_info_size = 40;
    /// zlib's `Z_OK` and `Z_BUF_ERROR`.
    constexpr int k_z_ok        = 0;
    constexpr int k_z_buf_error = -5;

    /// Whether a re-inflated save is taken: zlib success and exactly the state plus slot info.
    [[nodiscard]] constexpr auto
        accept_reinflated(int z_result, std::uint32_t got, std::uint32_t dest_size) -> bool {
        return z_result == k_z_ok && got == dest_size + k_slot_info_size;
    }

    /// Whether a cloud save inflated to the bare state size lacks the slot info the request wants.
    [[nodiscard]] constexpr auto cloud_needs_slot_info(std::uint32_t state_size,
                                                       std::uint32_t slot_info_size,
                                                       std::uint32_t inflated_size) -> bool {
        return slot_info_size != 0 && inflated_size == state_size;
    }
} // namespace games::tr::tr2013

namespace hooks {
    template<>
    struct HookTraits<games::tr::tr2013::SaveCompatibilityHook> {
        using Addrs        = games::game_data<games::tr::TR2013>::ResolvedAddresses;
        using PatternField = std::optional<std::uintptr_t> Addrs::*;

        static constexpr std::string_view name = "SaveCompatibility";

        using hard_deps = dep_list<>;
        using soft_deps = dep_list<>;

        // Each build matches only its own half: the Steam build the Steam Cloud
        // read, non-Steam builds the local-save read.
        static constexpr auto required_patterns = std::array<PatternField, 0> {};
        static constexpr auto optional_patterns = std::to_array<PatternField>({
            &Addrs::cloud_inflate_result,
            &Addrs::save_inflate_result,
        });

        using Config = empty_config;

        static auto install(const Addrs &addrs) -> bool;
    };
} // namespace hooks
