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

namespace games::tr::tr2013 {
    struct FovScaleHook {};

    /// Offset of the vertical FOV, in radians, in the camera state the controllers write.
    inline constexpr std::uint32_t k_camera_fov_offset = 0xA0;

    /// Base register of `fstp dword ptr [reg+0A0h]` at `code`, as the ModRM rm field (0 = eax
    /// through 7 = edi), or nothing when `code` is any other instruction. The GOG build stores
    /// the controllers' FOV this way, through x87, where Steam and Epic use `movss`.
    [[nodiscard]] inline auto x87_fov_store_base(const std::array<std::uint8_t, 6> &code)
        -> std::optional<std::uint8_t> {
        constexpr std::uint32_t k_op_fld_fstp_m32 = 0xD9U;
        constexpr std::uint32_t k_mod_disp32      = 0b10U;
        constexpr std::uint32_t k_reg_fstp        = 3U;
        constexpr std::uint32_t k_rm_sib          = 4U;

        const auto [opcode, modrm_byte, d0, d1, d2, d3] = code;
        if (opcode != k_op_fld_fstp_m32) {
            return std::nullopt;
        }
        const std::uint32_t modrm = modrm_byte;
        const std::uint32_t rm    = modrm & 0x7U;
        if ((modrm >> 6U) != k_mod_disp32 || ((modrm >> 3U) & 0x7U) != k_reg_fstp ||
            rm == k_rm_sib) {
            return std::nullopt;
        }
        const std::uint32_t disp =
            static_cast<std::uint32_t>(d0) | (static_cast<std::uint32_t>(d1) << 8U) |
            (static_cast<std::uint32_t>(d2) << 16U) | (static_cast<std::uint32_t>(d3) << 24U);
        if (disp != k_camera_fov_offset) {
            return std::nullopt;
        }
        return static_cast<std::uint8_t>(rm);
    }
} // namespace games::tr::tr2013

namespace hooks {
    template<>
    struct HookTraits<games::tr::tr2013::FovScaleHook> {
        using Addrs        = games::game_data<games::tr::TR2013>::ResolvedAddresses;
        using PatternField = std::optional<std::uintptr_t> Addrs::*;

        static constexpr std::string_view name = "FovScale";

        using hard_deps = dep_list<>;
        using soft_deps = dep_list<>;

        static constexpr auto required_patterns = std::to_array<PatternField>({
            &Addrs::fov_exploration_store,
            &Addrs::fov_aim_store,
            &Addrs::fov_force_store,
            &Addrs::fov_anchored_store,
        });
        static constexpr auto optional_patterns = std::array<PatternField, 0> {};

        struct Config : config_base<Config> {
            ini_field<float> multiplier {"Camera", "FovMultiplier", 1.0F};

            static constexpr std::size_t field_count = 1;
            static constexpr auto        field_ptrs  = std::tuple {&Config::multiplier};
        };

        static auto install(const Addrs &addrs) -> bool;
    };
} // namespace hooks
