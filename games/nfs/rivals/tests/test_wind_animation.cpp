#include <limits>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "games/nfs/rivals/hooks/wind_animation.hpp"

using Catch::Approx;
using games::nfs::rivals::wind_step_scale;

TEST_CASE("Wind steps keep their size at 30 FPS", "[nfs-rivals][wind]") {
    CHECK(wind_step_scale(1.0F / 30.0F) == Approx(1.0F));
}

TEST_CASE("Wind steps shrink with the frame time", "[nfs-rivals][wind]") {
    CHECK(wind_step_scale(1.0F / 120.0F) == Approx(0.25F));
    CHECK(wind_step_scale(1.0F / 45.0F) == Approx(30.0F / 45.0F));
}

TEST_CASE("A hitch advances the wind by a few steps at most", "[nfs-rivals][wind]") {
    CHECK(wind_step_scale(2.0F) == Approx(3.0F));
}

TEST_CASE("No measured time stops the wind step", "[nfs-rivals][wind]") {
    CHECK(wind_step_scale(0.0F) == Approx(0.0F));
    CHECK(wind_step_scale(-1.0F) == Approx(0.0F));
    CHECK(wind_step_scale(std::numeric_limits<float>::quiet_NaN()) == Approx(0.0F));
}
