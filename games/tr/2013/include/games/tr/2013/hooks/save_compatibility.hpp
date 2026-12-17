#pragma once

#include <cstddef>
#include <cstdint>

#include <array>
#include <optional>
#include <string_view>

#include "core/hooks/registry/config_base.hpp"
#include "core/hooks/registry/dep_list.hpp"
#include "core/hooks/registry/hook_traits.hpp"

#include "games/tr/2013/game_data.hpp"
#include "games/tr/2013/structs.hpp"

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

    /// Base register of `mov eax, [reg+54h]` at `code`, the load of `CloudSaveRequest::slot`, as
    /// the ModRM rm field (0 = eax through 7 = edi, never 4), or nothing when `code` is any
    /// other instruction. It follows the cloud read's inflate and names the register holding the
    /// request: `edi` on Steam, `esi` on GOG.
    [[nodiscard]] inline auto cloud_request_register(const std::array<std::uint8_t, 3> &code)
        -> std::optional<std::uint8_t> {
        constexpr std::uint32_t k_op_mov_r32_rm32 = 0x8BU;
        constexpr std::uint32_t k_mod_disp8       = 0b01U;
        constexpr std::uint32_t k_reg_eax         = 0U;
        constexpr std::uint32_t k_rm_sib          = 4U;

        const auto [opcode, modrm_byte, disp] = code;
        if (opcode != k_op_mov_r32_rm32) {
            return std::nullopt;
        }
        const std::uint32_t modrm = modrm_byte;
        const std::uint32_t rm    = modrm & 0x7U;
        if ((modrm >> 6U) != k_mod_disp8 || ((modrm >> 3U) & 0x7U) != k_reg_eax || rm == k_rm_sib ||
            disp != offsetof(CloudSaveRequest, slot)) {
            return std::nullopt;
        }
        return static_cast<std::uint8_t>(rm);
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

        // Each build matches only its own half: Steam and GOG the cloud read,
        // Epic the local-save read.
        static constexpr auto required_patterns = std::array<PatternField, 0> {};
        static constexpr auto optional_patterns = std::to_array<PatternField>({
            &Addrs::cloud_inflate_result,
            &Addrs::save_inflate_result,
        });

        using Config = empty_config;

        static auto install(const Addrs &addrs) -> bool;
    };
} // namespace hooks
