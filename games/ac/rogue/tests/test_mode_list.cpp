#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <array>
#include <tuple>
#include <vector>

#include <dxgi.h>

#include <catch2/catch_test_macros.hpp>

#include "games/ac/rogue/mode_list.hpp"

using games::ac::rogue::prepare_modes;
using games::ac::rogue::refresh_hz;

namespace {
    auto mode(std::uint32_t w, std::uint32_t h, std::uint32_t num, std::uint32_t den = 1)
        -> DXGI_MODE_DESC {
        DXGI_MODE_DESC m {};
        m.Width                   = w;
        m.Height                  = h;
        m.RefreshRate.Numerator   = num;
        m.RefreshRate.Denominator = den;
        return m;
    }

    auto key(const DXGI_MODE_DESC &m) -> std::tuple<std::uint32_t, std::uint32_t, std::uint32_t> {
        return {m.Width, m.Height, refresh_hz(m)};
    }
} // namespace

TEST_CASE("refresh_hz rounds to whole Hz and treats a zero denominator as 0", "[rogue][modes]") {
    CHECK(refresh_hz(mode(0, 0, 60)) == 60);
    CHECK(refresh_hz(mode(0, 0, 60000, 1001)) == 60);
    CHECK(refresh_hz(mode(0, 0, 144000, 1001)) == 144);
    CHECK(refresh_hz(mode(0, 0, 119, 2)) == 60);
    CHECK(refresh_hz(mode(0, 0, 0, 1)) == 0);
    CHECK(refresh_hz(mode(0, 0, 0, 0)) == 0);
    CHECK(refresh_hz(mode(0, 0, 60, 0)) == 0);
}

TEST_CASE("prepare_modes drops modes below 800x600 and sorts by width, height, refresh",
          "[rogue][modes]") {
    std::vector modes {
        mode(1920, 1080, 144),
        mode(640, 480, 60),
        mode(2560, 1080, 60),
        mode(799, 600, 60),
        mode(1920, 1200, 60),
        mode(800, 599, 60),
        mode(1920, 1080, 60000, 1001),
        mode(1280, 720, 60),
        mode(1920, 1080, 0, 0),
        mode(800, 600, 75),
    };
    prepare_modes(modes);

    using Key           = std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>;
    constexpr auto want = std::to_array<Key>({
        {800, 600, 75},
        {1280, 720, 60},
        {1920, 1080, 0},
        {1920, 1080, 60},
        {1920, 1080, 144},
        {1920, 1200, 60},
        {2560, 1080, 60},
    });
    REQUIRE(modes.size() == want.size());
    for (std::size_t i = 0; i < want.size(); ++i) {
        CHECK(key(modes.at(i)) == want.at(i));
    }
}

TEST_CASE("prepare_modes orders refresh rates that round equal as ties", "[rogue][modes]") {
    std::vector modes {
        mode(1920, 1080, 120),
        mode(1920, 1080, 60),
        mode(1920, 1080, 60000, 1001),
        mode(1920, 1080, 59),
    };
    prepare_modes(modes);

    CHECK(std::ranges::is_sorted(modes, {}, key));
    CHECK(refresh_hz(modes.front()) == 59);
    CHECK(refresh_hz(modes.back()) == 120);
}

TEST_CASE("prepare_modes can leave nothing", "[rogue][modes]") {
    std::vector modes {mode(640, 480, 60), mode(1024, 576, 60)};
    prepare_modes(modes);
    CHECK(modes.empty());

    std::vector<DXGI_MODE_DESC> none;
    prepare_modes(none);
    CHECK(none.empty());
}
