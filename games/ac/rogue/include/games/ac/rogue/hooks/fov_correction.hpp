#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

#include "core/hooks/registry/config_base.hpp"
#include "core/hooks/registry/dep_list.hpp"
#include "core/hooks/registry/hook_traits.hpp"
#include "core/hooks/registry/ini_field.hpp"
#include "core/hooks/registry/parsers.hpp"
#include "core/util/bitfield.hpp"

#include "games/ac/rogue/game_data.hpp"
#include "games/ac/rogue/hooks/viewport_fitting.hpp"

namespace games::ac::rogue {
    /// How `FOVCorrection` adapts the FOV to the aspect ratio.
    // NOLINTNEXTLINE(readability-enum-initial-value)
    enum class FovMode : std::uint8_t {
        Auto     = 0, ///< 16:9 horizontal FOV below 16:9, the game's vertical FOV above.
        VertPlus = 1, ///< The game's vertical FOV at every aspect.
        HorPlus  = 2, ///< 16:9 horizontal FOV at every aspect.
        _count,
    };
    static_assert(util::bitfield::counted_enum<FovMode>);

    /// Vertical FOV multiplier that keeps the 16:9 horizontal FOV at `aspect`:
    /// `2 * atan(k_fov_base_zoom * (16/9) / aspect)` over `2 * atan(k_fov_base_zoom)`, so above 1
    /// below 16:9 and below 1 above it. Returns 1 at 16:9 or when the aspect is not positive.
    [[nodiscard]] inline auto compute_hor_plus_correction(float aspect) -> float {
        using Data = games::game_data<games::ac::Rogue>;

        if (aspect <= 0.0F || std::abs(aspect - Data::k_default_aspect) < Data::k_float_tolerance) {
            return 1.0F;
        }

        const float ratio     = Data::k_default_aspect / aspect;
        const float corrected = 2.0F * std::atan(Data::k_fov_base_zoom * ratio);
        const float original  = 2.0F * std::atan(Data::k_fov_base_zoom);
        return corrected / original;
    }

    /// Whether `mode` applies `compute_hor_plus_correction` at `aspect`.
    [[nodiscard]] constexpr auto applies_hor_plus(FovMode mode, float aspect) -> bool {
        switch (mode) {
            case FovMode::Auto:
                return aspect < games::game_data<games::ac::Rogue>::k_default_aspect;
            case FovMode::VertPlus:
                return false;
            case FovMode::HorPlus:
                return true;
            case FovMode::_count:
            default:
                std::unreachable();
        }
    }

    struct FOVCorrectionHook {};
} // namespace games::ac::rogue

namespace hooks {
    /// Accepts `Auto`, `VertPlus` and `HorPlus` in any case, or an index below
    /// `FovMode::_count`; anything else yields `FovMode::Auto`.
    template<>
    struct default_parser<games::ac::rogue::FovMode> {
        [[maybe_unused]] static auto operator()(const std::string &s) -> games::ac::rogue::FovMode {
            constexpr auto table =
                std::to_array<std::pair<std::string_view, games::ac::rogue::FovMode>>({
                    {"Auto", games::ac::rogue::FovMode::Auto},
                    {"VertPlus", games::ac::rogue::FovMode::VertPlus},
                    {"HorPlus", games::ac::rogue::FovMode::HorPlus},
                });
            return detail::parse_enum(s, table, games::ac::rogue::FovMode::Auto);
        }
    };

    template<>
    struct HookTraits<games::ac::rogue::FOVCorrectionHook> {
        using Addrs        = games::game_data<games::ac::Rogue>::ResolvedAddresses;
        using PatternField = std::optional<std::uintptr_t> Addrs::*;

        static constexpr std::string_view name = "FOVCorrection";

        using hard_deps = dep_list<games::ac::rogue::ViewportFittingHook>;
        using soft_deps = dep_list<>;

        static constexpr auto required_patterns = std::to_array<PatternField>({
            &Addrs::fov_store,
        });
        static constexpr auto optional_patterns = std::array<PatternField, 0> {};

        struct Config : config_base<Config> {
            ini_field<games::ac::rogue::FovMode> mode {
                "FOV", "Mode", games::ac::rogue::FovMode::Auto};
            ini_field<float> multiplier {"FOV", "Multiplier", 1.0F};

            static constexpr std::size_t field_count = 2;
            static constexpr auto field_ptrs = std::tuple {&Config::mode, &Config::multiplier};
        };

        static auto install(const Addrs &addrs) -> bool;
    };
} // namespace hooks
