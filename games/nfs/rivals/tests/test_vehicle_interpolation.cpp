#include <cmath>
#include <cstddef>
#include <cstdint>

#include <bit>
#include <numbers>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "games/nfs/rivals/transform_interp.hpp"

using Catch::Approx;
using games::nfs::rivals::interpolate;
using games::nfs::rivals::k_world_space_marker;
using games::nfs::rivals::LinearTransform;
using games::nfs::rivals::Quat;
using games::nfs::rivals::quat_from_rows;
using games::nfs::rivals::rows_from_quat;
using games::nfs::rivals::slerp;
using games::nfs::rivals::VehiclePose;

namespace {
    // Rotation of `angle` radians about the up (Y) axis, translated to (x, y, z).
    auto yaw(float angle, float x = 0.0F, float y = 0.0F, float z = 0.0F) -> LinearTransform {
        const float     c = std::cos(angle);
        const float     s = std::sin(angle);
        LinearTransform t {};
        t.right   = {c, 0.0F, -s, 0.0F};
        t.up      = {0.0F, 1.0F, 0.0F, 0.0F};
        t.forward = {s, 0.0F, c, 0.0F};
        t.trans   = {x, y, z, 1.0F};
        return t;
    }

    void check_rows_near(const LinearTransform &a, const LinearTransform &b) {
        for (std::size_t i = 0; i < 3; ++i) {
            CHECK(a.right.at(i) == Approx(b.right.at(i)).margin(1e-5));
            CHECK(a.up.at(i) == Approx(b.up.at(i)).margin(1e-5));
            CHECK(a.forward.at(i) == Approx(b.forward.at(i)).margin(1e-5));
            CHECK(a.trans.at(i) == Approx(b.trans.at(i)).margin(1e-4));
        }
    }

    // Rotation of half a turn about the right (X) or forward (Z) axis.
    auto half_turn_about_right() -> LinearTransform {
        LinearTransform t {};
        t.right   = {1.0F, 0.0F, 0.0F, 0.0F};
        t.up      = {0.0F, -1.0F, 0.0F, 0.0F};
        t.forward = {0.0F, 0.0F, -1.0F, 0.0F};
        t.trans   = {0.0F, 0.0F, 0.0F, 1.0F};
        return t;
    }

    auto half_turn_about_forward() -> LinearTransform {
        LinearTransform t {};
        t.right   = {-1.0F, 0.0F, 0.0F, 0.0F};
        t.up      = {0.0F, -1.0F, 0.0F, 0.0F};
        t.forward = {0.0F, 0.0F, 1.0F, 0.0F};
        t.trans   = {0.0F, 0.0F, 0.0F, 1.0F};
        return t;
    }

    constexpr float k_quarter_turn = std::numbers::pi_v<float> / 2.0F;
} // namespace

TEST_CASE("quat_from_rows and rows_from_quat round-trip a rotation", "[nfs-rivals][interp]") {
    const auto t    = yaw(0.7F, 1.0F, 2.0F, 3.0F);
    auto       back = t;
    rows_from_quat(quat_from_rows(t), back);
    check_rows_near(back, t);
}

TEST_CASE("quat_from_rows round-trips rotations whose trace is not positive",
          "[nfs-rivals][interp]") {
    // A car heading almost backwards (largest diagonal: up), upside down along its length
    // (largest: right) and rolled onto its roof (largest: forward).
    for (const auto &t :
         {yaw(2.8F, 1.0F, 2.0F, 3.0F), half_turn_about_right(), half_turn_about_forward()}) {
        auto back = t;
        rows_from_quat(quat_from_rows(t), back);
        check_rows_near(back, t);
    }
}

TEST_CASE("slerp blends headings near a half turn", "[nfs-rivals][interp]") {
    auto mid = yaw(0.0F);
    rows_from_quat(slerp(quat_from_rows(yaw(2.6F)), quat_from_rows(yaw(3.0F)), 0.5F), mid);
    check_rows_near(mid, yaw(2.8F));
}

TEST_CASE("slerp returns its endpoints at 0 and 1", "[nfs-rivals][interp]") {
    const Quat a   = quat_from_rows(yaw(0.1F));
    const Quat b   = quat_from_rows(yaw(0.9F));
    const Quat at0 = slerp(a, b, 0.0F);
    const Quat at1 = slerp(a, b, 1.0F);
    CHECK(at0.w == Approx(a.w));
    CHECK(at0.y == Approx(a.y));
    CHECK(at1.w == Approx(b.w));
    CHECK(at1.y == Approx(b.y));
}

TEST_CASE("slerp takes the shorter arc when the quaternions point apart", "[nfs-rivals][interp]") {
    const Quat a = quat_from_rows(yaw(0.0F));
    Quat       b = quat_from_rows(yaw(0.4F));
    b            = {.x = -b.x, .y = -b.y, .z = -b.z, .w = -b.w};
    auto mid     = yaw(0.0F);
    rows_from_quat(slerp(a, b, 0.5F), mid);
    check_rows_near(mid, yaw(0.2F));
}

TEST_CASE("interpolate blends translation linearly and rotation along the arc",
          "[nfs-rivals][interp]") {
    const auto prev = yaw(0.0F, 0.0F, 0.0F, 0.0F);
    const auto curr = yaw(k_quarter_turn, 2.0F, 4.0F, -6.0F);
    check_rows_near(interpolate(prev, curr, 0.5F), yaw(k_quarter_turn / 2.0F, 1.0F, 2.0F, -3.0F));
}

TEST_CASE("interpolate clamps the factor to the two poses", "[nfs-rivals][interp]") {
    const auto prev = yaw(0.2F, 1.0F, 0.0F, 0.0F);
    const auto curr = yaw(0.4F, 3.0F, 0.0F, 0.0F);
    check_rows_near(interpolate(prev, curr, -1.0F), prev);
    check_rows_near(interpolate(prev, curr, 2.0F), curr);
    check_rows_near(interpolate(prev, curr, std::nanf("")), curr);
}

TEST_CASE("VehiclePose shows the first pose it sees at any factor", "[nfs-rivals][interp]") {
    VehiclePose pose;
    CHECK_FALSE(pose.valid());
    pose.on_tick(yaw(0.3F, 5.0F, 0.0F, 0.0F));
    CHECK(pose.valid());
    check_rows_near(pose.frame(0.0F), yaw(0.3F, 5.0F, 0.0F, 0.0F));
    check_rows_near(pose.frame(0.5F), yaw(0.3F, 5.0F, 0.0F, 0.0F));
}

TEST_CASE("VehiclePose interpolates between the last two ticks", "[nfs-rivals][interp]") {
    VehiclePose pose;
    pose.on_tick(yaw(0.0F, 0.0F, 0.0F, 0.0F));
    pose.on_tick(yaw(0.0F, 3.0F, 0.0F, 0.0F));
    check_rows_near(pose.frame(0.0F), yaw(0.0F, 0.0F, 0.0F, 0.0F));
    check_rows_near(pose.frame(1.0F / 3.0F), yaw(0.0F, 1.0F, 0.0F, 0.0F));
    check_rows_near(pose.frame(1.0F), yaw(0.0F, 3.0F, 0.0F, 0.0F));
    CHECK(pose.sim().trans.at(0) == 3.0F);
}

TEST_CASE("VehiclePose snaps over a teleport instead of sliding", "[nfs-rivals][interp]") {
    VehiclePose pose;
    pose.on_tick(yaw(0.0F, 0.0F, 0.0F, 0.0F));
    pose.on_tick(yaw(0.0F, 50.0F, 0.0F, 0.0F));
    check_rows_near(pose.frame(0.0F), yaw(0.0F, 50.0F, 0.0F, 0.0F));
}

TEST_CASE("VehiclePose snaps over a sudden turn", "[nfs-rivals][interp]") {
    VehiclePose pose;
    pose.on_tick(yaw(0.0F));
    pose.on_tick(yaw(k_quarter_turn));
    check_rows_near(pose.frame(0.0F), yaw(k_quarter_turn));
}

TEST_CASE("VehiclePose forgets its history on reset", "[nfs-rivals][interp]") {
    VehiclePose pose;
    pose.on_tick(yaw(0.0F, 0.0F, 0.0F, 0.0F));
    pose.reset();
    CHECK_FALSE(pose.valid());
    pose.on_tick(yaw(0.0F, 4.0F, 0.0F, 0.0F));
    check_rows_near(pose.frame(0.0F), yaw(0.0F, 4.0F, 0.0F, 0.0F));
}

TEST_CASE("interpolate keeps the world-space marker in the translation's fourth lane",
          "[nfs-rivals][interp]") {
    auto prev        = yaw(0.0F, 0.0F, 0.0F, 0.0F);
    auto curr        = yaw(0.3F, 2.0F, 0.0F, 0.0F);
    prev.trans.at(3) = std::bit_cast<float>(k_world_space_marker);
    curr.trans.at(3) = std::bit_cast<float>(k_world_space_marker);
    const auto mid   = interpolate(prev, curr, 0.5F);
    CHECK(std::bit_cast<std::uint32_t>(mid.trans.at(3)) == k_world_space_marker);
    CHECK(mid.trans.at(0) == Approx(1.0F));
}

TEST_CASE("lerp blends the first three lanes and keeps the fourth from the end vector",
          "[nfs-rivals][interp]") {
    const games::nfs::rivals::Vector4 a {.xyzw = {0.0F, 2.0F, -4.0F, 7.0F}};
    const games::nfs::rivals::Vector4 b {.xyzw = {4.0F, 6.0F, 4.0F, 9.0F}};
    const auto                        mid = games::nfs::rivals::lerp(a, b, 0.25F);
    CHECK(mid.xyzw.at(0) == Approx(1.0F));
    CHECK(mid.xyzw.at(1) == Approx(3.0F));
    CHECK(mid.xyzw.at(2) == Approx(-2.0F));
    CHECK(mid.xyzw.at(3) == 9.0F);
}

TEST_CASE("lerp clamps the factor and treats NaN as the end vector", "[nfs-rivals][interp]") {
    const games::nfs::rivals::Vector4 a {.xyzw = {1.0F, 1.0F, 1.0F, 0.0F}};
    const games::nfs::rivals::Vector4 b {.xyzw = {3.0F, 3.0F, 3.0F, 0.0F}};
    CHECK(games::nfs::rivals::lerp(a, b, -1.0F).xyzw.at(0) == 1.0F);
    CHECK(games::nfs::rivals::lerp(a, b, 5.0F).xyzw.at(0) == 3.0F);
    CHECK(games::nfs::rivals::lerp(a, b, std::nanf("")).xyzw.at(0) == 3.0F);
}

TEST_CASE("scalar lerp blends, clamps the factor and treats NaN as the end value",
          "[nfs-rivals][interp]") {
    CHECK(games::nfs::rivals::lerp(1.0F, 3.0F, 0.25F) == Approx(1.5F));
    CHECK(games::nfs::rivals::lerp(1.0F, 3.0F, -1.0F) == 1.0F);
    CHECK(games::nfs::rivals::lerp(1.0F, 3.0F, 5.0F) == 3.0F);
    CHECK(games::nfs::rivals::lerp(1.0F, 3.0F, std::nanf("")) == 3.0F);
}

TEST_CASE("VectorHistory blends the last two ticks and starts from the first value",
          "[nfs-rivals][interp]") {
    games::nfs::rivals::VectorHistory history;
    CHECK_FALSE(history.valid());
    history.on_tick({.xyzw = {2.0F, 0.0F, 0.0F, 0.0F}});
    CHECK(history.frame(0.5F).xyzw.at(0) == 2.0F);
    history.on_tick({.xyzw = {6.0F, 0.0F, 0.0F, 0.0F}});
    CHECK(history.frame(0.0F).xyzw.at(0) == 2.0F);
    CHECK(history.frame(0.5F).xyzw.at(0) == Approx(4.0F));
    CHECK(history.frame(1.0F).xyzw.at(0) == 6.0F);
    history.reset();
    CHECK_FALSE(history.valid());
}

TEST_CASE("is_teleport sees through the quaternion sign flip", "[nfs-rivals][interp]") {
    // Yaw 2.0 to 2.2 rad: the rotations' quaternions have opposite signs in the w lane.
    CHECK_FALSE(games::nfs::rivals::is_teleport(yaw(2.0F), yaw(2.2F)));
    VehiclePose pose;
    pose.on_tick(yaw(2.0F));
    pose.on_tick(yaw(2.2F));
    check_rows_near(pose.frame(0.5F), yaw(2.1F));
}

TEST_CASE("is_teleport thresholds sit at 10 m and 45 degrees", "[nfs-rivals][interp]") {
    using games::nfs::rivals::is_teleport;
    constexpr float deg = std::numbers::pi_v<float> / 180.0F;
    CHECK_FALSE(is_teleport(yaw(0.0F), yaw(0.0F, 9.9F)));
    CHECK(is_teleport(yaw(0.0F), yaw(0.0F, 10.1F)));
    CHECK_FALSE(is_teleport(yaw(0.0F), yaw(44.0F * deg)));
    CHECK(is_teleport(yaw(0.0F), yaw(46.0F * deg)));
}

TEST_CASE("VehiclePose blends the last two of three ticks", "[nfs-rivals][interp]") {
    VehiclePose pose;
    pose.on_tick(yaw(0.0F, 0.0F));
    pose.on_tick(yaw(0.0F, 2.0F));
    pose.on_tick(yaw(0.0F, 6.0F));
    check_rows_near(pose.frame(0.5F), yaw(0.0F, 4.0F));
}
