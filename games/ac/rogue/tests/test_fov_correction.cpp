#include <cstddef>

#include <array>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "games/ac/rogue/hooks/fov_correction.hpp"

using games::ac::rogue::applies_hor_plus;
using games::ac::rogue::compute_hor_plus_correction;
using games::ac::rogue::FovMode;

namespace {
    constexpr float k_16_9 = 16.0F / 9.0F;
} // namespace

TEST_CASE("compute_hor_plus_correction is 1 at 16:9 and for no aspect", "[rogue][fov]") {
    CHECK(compute_hor_plus_correction(k_16_9) == 1.0F);
    CHECK(compute_hor_plus_correction(1920.0F / 1080.0F) == 1.0F);
    CHECK(compute_hor_plus_correction(0.0F) == 1.0F);
    CHECK(compute_hor_plus_correction(-1.5F) == 1.0F);
}

TEST_CASE("compute_hor_plus_correction matches atan(0.768 * (16/9) / aspect) / atan(0.768)",
          "[rogue][fov]") {
    CHECK(compute_hor_plus_correction(4.0F / 3.0F) == Catch::Approx(1.2173288).epsilon(1e-5));
    CHECK(compute_hor_plus_correction(16.0F / 10.0F) == Catch::Approx(1.0786416).epsilon(1e-5));
    CHECK(compute_hor_plus_correction(21.0F / 9.0F) == Catch::Approx(0.8083765).epsilon(1e-5));
    CHECK(compute_hor_plus_correction(32.0F / 9.0F) == Catch::Approx(0.5598188).epsilon(1e-5));
}

TEST_CASE("compute_hor_plus_correction falls as the aspect widens", "[rogue][fov]") {
    constexpr auto aspects =
        std::to_array<float>({1.0F, 4.0F / 3.0F, 1.6F, 1.7F, 1.85F, 21.0F / 9.0F, 48.0F / 9.0F});
    for (std::size_t i = 1; i < aspects.size(); ++i) {
        CHECK(compute_hor_plus_correction(aspects.at(i)) <
              compute_hor_plus_correction(aspects.at(i - 1)));
    }
}

TEST_CASE("applies_hor_plus: Auto only below 16:9, the others fixed", "[rogue][fov]") {
    CHECK(applies_hor_plus(FovMode::Auto, 4.0F / 3.0F));
    CHECK_FALSE(applies_hor_plus(FovMode::Auto, k_16_9));
    CHECK_FALSE(applies_hor_plus(FovMode::Auto, 21.0F / 9.0F));

    for (const float aspect : {4.0F / 3.0F, k_16_9, 21.0F / 9.0F}) {
        CHECK_FALSE(applies_hor_plus(FovMode::VertPlus, aspect));
        CHECK(applies_hor_plus(FovMode::HorPlus, aspect));
    }
}
