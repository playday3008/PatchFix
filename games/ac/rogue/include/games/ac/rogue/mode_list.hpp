#pragma once

#include <cmath>
#include <cstdint>

#include <algorithm>
#include <vector>

#include <dxgi.h>

namespace games::ac::rogue {
    // The engine drops anything smaller than this before the list is built.
    inline constexpr std::uint32_t k_min_mode_width  = 800;
    inline constexpr std::uint32_t k_min_mode_height = 600;

    /// Refresh rate of `mode` rounded to whole Hz; 0 when the denominator is 0.
    [[nodiscard]] inline auto refresh_hz(const DXGI_MODE_DESC &mode) -> std::uint32_t {
        if (mode.RefreshRate.Denominator == 0) {
            return 0;
        }
        const auto num = static_cast<float>(mode.RefreshRate.Numerator);
        const auto den = static_cast<float>(mode.RefreshRate.Denominator);
        return static_cast<std::uint32_t>(std::lround(num / den));
    }

    /// Drops modes below the engine's minimum and sorts the rest by (width, height, refresh), the
    /// order the engine's index lookup binary-searches.
    inline void prepare_modes(std::vector<DXGI_MODE_DESC> &modes) {
        std::erase_if(modes, [](const DXGI_MODE_DESC &mode) -> bool {
            return mode.Width < k_min_mode_width || mode.Height < k_min_mode_height;
        });
        std::ranges::sort(modes, [](const DXGI_MODE_DESC &a, const DXGI_MODE_DESC &b) -> bool {
            if (a.Width != b.Width) {
                return a.Width < b.Width;
            }
            if (a.Height != b.Height) {
                return a.Height < b.Height;
            }
            return refresh_hz(a) < refresh_hz(b);
        });
    }
} // namespace games::ac::rogue
