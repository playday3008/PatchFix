#include <cmath>
#include <cstddef>

#include <array>
#include <numbers>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "games/nfs/rivals/transform_interp.hpp"

using Catch::Approx;
using games::nfs::rivals::LinearTransform;
using games::nfs::rivals::multiply;
using games::nfs::rivals::rebase;

namespace {
    // Rotation of `angle` radians about the up (Y) axis, translated to (x, y, z).
    auto pose(float x, float y, float z, float angle = 0.0F) -> LinearTransform {
        const float     c = std::cos(angle);
        const float     s = std::sin(angle);
        LinearTransform t {};
        t.right   = {c, 0.0F, -s, 0.0F};
        t.up      = {0.0F, 1.0F, 0.0F, 0.0F};
        t.forward = {s, 0.0F, c, 0.0F};
        t.trans   = {x, y, z, 1.0F};
        return t;
    }

    void check_same(const LinearTransform &a, const LinearTransform &b) {
        for (std::size_t i = 0; i < 3; ++i) {
            CHECK(a.right.at(i) == Approx(b.right.at(i)).margin(1e-5));
            CHECK(a.up.at(i) == Approx(b.up.at(i)).margin(1e-5));
            CHECK(a.forward.at(i) == Approx(b.forward.at(i)).margin(1e-5));
            CHECK(a.trans.at(i) == Approx(b.trans.at(i)).margin(1e-4));
        }
    }
} // namespace

TEST_CASE("multiply places a local transform in its parent", "[nfs-rivals][rebase]") {
    // A seat 1 m along the parent's forward axis, the parent turned a quarter to the right.
    const LinearTransform placed =
        multiply(pose(0.0F, 0.0F, 1.0F), pose(10.0F, 0.0F, 0.0F, std::numbers::pi_v<float> / 2.0F));
    CHECK(placed.trans.at(0) == Approx(11.0F));
    CHECK(placed.trans.at(2) == Approx(0.0F).margin(1e-5));
}

TEST_CASE("rebase moves the parent itself onto the new parent", "[nfs-rivals][rebase]") {
    const LinearTransform from = pose(3.0F, 1.0F, -2.0F, 0.4F);
    const LinearTransform to   = pose(5.0F, 1.5F, 7.0F, -0.9F);
    check_same(rebase(from, from, to), to);
}

TEST_CASE("rebase keeps what rides on the parent where it sits on it", "[nfs-rivals][rebase]") {
    const LinearTransform local = pose(0.4F, 0.6F, -0.3F, 0.2F);
    const LinearTransform from  = pose(3.0F, 1.0F, -2.0F, 0.4F);
    const LinearTransform to    = pose(5.0F, 1.5F, 7.0F, -0.9F);
    check_same(rebase(multiply(local, from), from, to), multiply(local, to));
}

TEST_CASE("rebase carries a mirrored transform along unchanged in shape", "[nfs-rivals][rebase]") {
    // A right-side wheel's effect frame: its right axis flipped, so not a rotation.
    LinearTransform local = pose(0.8F, -0.3F, 1.4F, 0.3F);
    for (float &v : local.right) {
        v = -v;
    }
    const LinearTransform from = pose(3.0F, 1.0F, -2.0F, 0.4F);
    const LinearTransform to   = pose(5.0F, 1.5F, 7.0F, -0.9F);
    check_same(rebase(multiply(local, from), from, to), multiply(local, to));
    check_same(rebase(multiply(local, from), from, from), multiply(local, from));
}

TEST_CASE("rebase stays precise far from the origin", "[nfs-rivals][rebase]") {
    // Float translations near 12 km resolve to about 1 mm. `to` sits near the origin so the result
    // is fine-grained too, and the translation has to match a double-precision rebase of the same
    // inputs to well under that: only the subtract-first form of `relative` does.
    const LinearTransform local = pose(0.8F, -0.3F, 1.4F, 0.3F);
    const LinearTransform from  = pose(12000.37F, 25.1F, -11980.62F, 0.4F);
    const LinearTransform to    = pose(3.91F, 0.4F, -5.2F, -0.9F);
    const LinearTransform t     = multiply(local, from);

    // Row-vector convention: v * M = v.x * right + v.y * up + v.z * forward.
    const auto apply = [](const LinearTransform       &m,
                          const std::array<double, 3> &v) -> std::array<double, 3> {
        std::array<double, 3> out {};
        for (std::size_t i = 0; i < 3; ++i) {
            out.at(i) = (v.at(0) * static_cast<double>(m.right.at(i))) +
                        (v.at(1) * static_cast<double>(m.up.at(i))) +
                        (v.at(2) * static_cast<double>(m.forward.at(i)));
        }
        return out;
    };
    // v * M^T: rotation by the inverse.
    const auto unapply = [](const LinearTransform       &m,
                            const std::array<double, 3> &v) -> std::array<double, 3> {
        return {
            (v.at(0) * static_cast<double>(m.right.at(0))) +
                (v.at(1) * static_cast<double>(m.right.at(1))) +
                (v.at(2) * static_cast<double>(m.right.at(2))),
            (v.at(0) * static_cast<double>(m.up.at(0))) +
                (v.at(1) * static_cast<double>(m.up.at(1))) +
                (v.at(2) * static_cast<double>(m.up.at(2))),
            (v.at(0) * static_cast<double>(m.forward.at(0))) +
                (v.at(1) * static_cast<double>(m.forward.at(1))) +
                (v.at(2) * static_cast<double>(m.forward.at(2))),
        };
    };
    std::array<double, 3> offset {};
    for (std::size_t i = 0; i < 3; ++i) {
        offset.at(i) = static_cast<double>(t.trans.at(i)) - static_cast<double>(from.trans.at(i));
    }
    const auto expected = apply(to, unapply(from, offset));

    const LinearTransform got = rebase(t, from, to);
    for (std::size_t i = 0; i < 3; ++i) {
        CHECK(static_cast<double>(got.trans.at(i)) ==
              Approx(static_cast<double>(to.trans.at(i)) + expected.at(i)).margin(2e-4));
    }
}
