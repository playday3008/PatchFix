#include <cmath>

#include <limits>
#include <numbers>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "games/nfs/rivals/hooks/wheel_spin.hpp"

using Catch::Approx;
using games::nfs::rivals::spin_quat;
using games::nfs::rivals::wheel_spin_angle;

namespace {
    constexpr float k_two_pi = std::numbers::pi_v<float> * 2.0F;
    constexpr float k_tick   = 1.0F / 30.0F;

    // Whether two angles name the same wheel position, whole turns apart.
    auto same_turn(float a, float b) -> bool {
        const float d = std::remainder(a - b, k_two_pi);
        return std::abs(d) < 1e-3F;
    }
} // namespace

TEST_CASE("Wheel spin lands on the ticks' angles", "[nfs-rivals][wheel]") {
    // 60 rad/s for a tick: 2 rad.
    CHECK(same_turn(wheel_spin_angle(10.0F, 12.0F, 60.0F, 60.0F, 0.0F, k_tick), 10.0F));
    CHECK(same_turn(wheel_spin_angle(10.0F, 12.0F, 60.0F, 60.0F, 1.0F, k_tick), 12.0F));
}

TEST_CASE("Wheel spin turns forward through several turns a tick", "[nfs-rivals][wheel]") {
    // 600 rad/s, about 20 rad (three turns) a tick: halfway is 10 rad on, never backwards.
    const float a0 = 100.0F;
    const float a1 = 120.0F;
    CHECK(same_turn(wheel_spin_angle(a0, a1, 600.0F, 600.0F, 0.5F, k_tick), 110.0F));
    CHECK(same_turn(wheel_spin_angle(a0, a1, 600.0F, 600.0F, 0.25F, k_tick), 105.0F));
}

TEST_CASE("Wheel spin follows a wheel spinning up within a tick", "[nfs-rivals][wheel]") {
    // From standstill to 120 rad/s: about 2 rad on average.
    CHECK(same_turn(wheel_spin_angle(0.0F, 2.0F, 0.0F, 120.0F, 0.5F, k_tick), 1.0F));
}

TEST_CASE("Wheel spin snaps when the angle jumps", "[nfs-rivals][wheel]") {
    // A reset sets the angle with the wheel at rest: show the new angle, do not sweep to it.
    CHECK(same_turn(wheel_spin_angle(5000.0F, 0.5F, 0.0F, 0.0F, 0.5F, k_tick), 0.5F));
    CHECK(same_turn(
        wheel_spin_angle(std::numeric_limits<float>::quiet_NaN(), 0.5F, 0.0F, 0.0F, 0.5F, k_tick),
        0.5F));
    // A jump while the wheel spins: far more than its angular velocities turn it in a tick.
    CHECK(same_turn(wheel_spin_angle(100.0F, 300.0F, 60.0F, 60.0F, 0.5F, k_tick), 300.0F));
}

TEST_CASE("Wheel spin follows the simulation's tick length", "[nfs-rivals][wheel]") {
    // 600 rad/s at 60 Hz: 10 rad a tick, halfway is 5 rad on.
    CHECK(same_turn(wheel_spin_angle(100.0F, 110.0F, 600.0F, 600.0F, 0.5F, 1.0F / 60.0F), 105.0F));
}

TEST_CASE("Wheel spin blends a tick that turned the wheel less than its speed allows",
          "[nfs-rivals][wheel]") {
    // A slowed tick: 600 rad/s but only 5 rad turned. Still a turn, not a jump.
    CHECK(same_turn(wheel_spin_angle(100.0F, 105.0F, 600.0F, 600.0F, 0.5F, k_tick), 102.5F));
}

TEST_CASE("Wheel spin turns backwards with a reversing wheel", "[nfs-rivals][wheel]") {
    CHECK(same_turn(wheel_spin_angle(100.0F, 98.0F, -60.0F, -60.0F, 0.5F, k_tick), 99.0F));
}

TEST_CASE("Wheel spin quaternion turns about the wheel's axis", "[nfs-rivals][wheel]") {
    const auto q = spin_quat(1.2F, 1);
    CHECK(q.at(0) == Approx(0.0F));
    CHECK(q.at(1) == Approx(std::sin(0.6F)));
    CHECK(q.at(2) == Approx(0.0F));
    CHECK(q.at(3) == Approx(std::cos(0.6F)));
}

TEST_CASE("Wheel spin stays accurate at a very large angle", "[nfs-rivals][wheel]") {
    // 1e6 rad is exactly representable; the blend must not lose the fraction to the magnitude.
    const float  a0       = 1000000.0F;
    const float  a1       = 1000002.0F;
    const float  got      = wheel_spin_angle(a0, a1, 60.0F, 60.0F, 0.5F, k_tick);
    const double expected = std::fmod(1000001.0, static_cast<double>(k_two_pi));
    CHECK(std::abs(std::remainder(static_cast<double>(got) - expected, k_two_pi)) < 1e-2);
}

TEST_CASE("Wheel spin treats a turn at its allowance as a turn, above it as a jump",
          "[nfs-rivals][wheel]") {
    // A wheel at rest is allowed a turn of exactly 1 rad.
    CHECK(same_turn(wheel_spin_angle(0.0F, 1.0F, 0.0F, 0.0F, 0.5F, k_tick), 0.5F));
    CHECK(same_turn(wheel_spin_angle(0.0F, 1.001F, 0.0F, 0.0F, 0.5F, k_tick), 1.001F));
}
