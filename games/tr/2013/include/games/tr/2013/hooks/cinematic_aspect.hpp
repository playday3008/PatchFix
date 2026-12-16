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

#include "games/tr/2013/game_data.hpp"
#include "games/tr/2013/structs.hpp"

namespace games::tr::tr2013 {
    struct CinematicAspectHook {};

    /// Destination register of `mov reg, [reg2+8]` at `code`, as the ModRM reg field (0 = eax
    /// through 7 = edi), or nothing when `code` is any other instruction or loads into `esp`,
    /// which the hook could not rewrite. That load fetches `PCGameShell::GetAspectRatio` from the
    /// vtable just before the cinematic camera calls it: into `eax` on Steam and Epic, into `edx`
    /// on GOG.
    [[nodiscard]] inline auto vtable_slot_register(const std::array<std::uint8_t, 3> &code)
        -> std::optional<std::uint8_t> {
        constexpr std::uint32_t k_op_mov_r32_rm32 = 0x8BU;
        constexpr std::uint32_t k_mod_disp8       = 0b01U;
        constexpr std::uint32_t k_rm_sib          = 4U;
        constexpr std::uint32_t k_reg_esp         = 4U;

        const auto [opcode, modrm_byte, disp] = code;
        if (opcode != k_op_mov_r32_rm32) {
            return std::nullopt;
        }
        const std::uint32_t modrm = modrm_byte;
        const std::uint32_t reg   = (modrm >> 3U) & 0x7U;
        if ((modrm >> 6U) != k_mod_disp8 || (modrm & 0x7U) == k_rm_sib || reg == k_reg_esp ||
            disp != offsetof(PCGameShellVtable, get_aspect_ratio)) {
            return std::nullopt;
        }
        return static_cast<std::uint8_t>(reg);
    }
} // namespace games::tr::tr2013

namespace hooks {
    template<>
    struct HookTraits<games::tr::tr2013::CinematicAspectHook> {
        using Addrs        = games::game_data<games::tr::TR2013>::ResolvedAddresses;
        using PatternField = std::optional<std::uintptr_t> Addrs::*;

        static constexpr std::string_view name = "CinematicAspect";

        using hard_deps = dep_list<>;
        using soft_deps = dep_list<>;

        static constexpr auto required_patterns = std::to_array<PatternField>({
            &Addrs::cinematic_aspect_call,
        });
        static constexpr auto optional_patterns = std::array<PatternField, 0> {};

        struct Config : config_base<Config> {
            ini_field<bool> clamp {"Camera", "ClampCinematicAspect", true};

            static constexpr std::size_t field_count = 1;
            static constexpr auto        field_ptrs  = std::tuple {&Config::clamp};
        };

        static auto install(const Addrs &addrs) -> bool;
    };
} // namespace hooks
