#include <cmath>
#include <cstdint>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "games/nfs/rivals/transform_interp.hpp"

using Catch::Approx;
using games::nfs::rivals::CameraHistory;
using games::nfs::rivals::CameraShot;
using games::nfs::rivals::CutHint;
using games::nfs::rivals::LinearTransform;

namespace {
    // Rotation of `angle` radians about the up (Y) axis, translated to (x, 0, 0).
    auto pose(float x, float angle = 0.0F) -> LinearTransform {
        const float     c = std::cos(angle);
        const float     s = std::sin(angle);
        LinearTransform t {};
        t.right   = {c, 0.0F, -s, 0.0F};
        t.up      = {0.0F, 1.0F, 0.0F, 0.0F};
        t.forward = {s, 0.0F, c, 0.0F};
        t.trans   = {x, 0.0F, 0.0F, 1.0F};
        return t;
    }

    // The shot `history` shows on tick `tick` at `t`, which must exist.
    auto shot_at(const CameraHistory &history, std::uint64_t tick, float t) -> CameraShot {
        const auto shot = history.frame(tick, t);
        REQUIRE(shot.has_value());
        return shot.value_or(CameraShot {});
    }
} // namespace

TEST_CASE("CameraHistory has nothing to show before a tick", "[nfs-rivals][tick-camera]") {
    const CameraHistory history;
    CHECK_FALSE(history.frame(0, 0.5F).has_value());
}

TEST_CASE("CameraHistory shows the only shot it has", "[nfs-rivals][tick-camera]") {
    CameraHistory history;
    history.on_tick(7, pose(2.0F), 60.0F);
    const CameraShot shot = shot_at(history, 7, 0.5F);
    CHECK(shot.transform.trans.at(0) == Approx(2.0F));
    CHECK(shot.fov == Approx(60.0F));
}

TEST_CASE("CameraHistory blends the shots of two consecutive ticks", "[nfs-rivals][tick-camera]") {
    CameraHistory history;
    history.on_tick(7, pose(0.0F), 60.0F);
    history.on_tick(8, pose(2.0F, 0.2F), 70.0F);
    const CameraShot shot = shot_at(history, 8, 0.25F);
    CHECK(shot.transform.trans.at(0) == Approx(0.5F));
    CHECK(shot.transform.forward.at(0) == Approx(std::sin(0.05F)).margin(1e-5));
    CHECK(shot.fov == Approx(62.5F));
}

TEST_CASE("CameraHistory snaps when the camera missed a tick", "[nfs-rivals][tick-camera]") {
    CameraHistory history;
    history.on_tick(7, pose(0.0F), 60.0F);
    history.on_tick(9, pose(2.0F), 70.0F);
    const CameraShot shot = shot_at(history, 9, 0.25F);
    CHECK(shot.transform.trans.at(0) == Approx(2.0F));
    CHECK(shot.fov == Approx(70.0F));
}

TEST_CASE("CameraHistory snaps across a cut", "[nfs-rivals][tick-camera]") {
    CameraHistory history;
    history.on_tick(7, pose(0.0F), 60.0F);
    history.on_tick(8, pose(50.0F), 60.0F);
    const CameraShot shot = shot_at(history, 8, 0.25F);
    CHECK(shot.transform.trans.at(0) == Approx(50.0F));
}

TEST_CASE("CameraHistory snaps when told the shot is a cut", "[nfs-rivals][tick-camera]") {
    CameraHistory history;
    history.on_tick(7, pose(0.0F), 60.0F);
    history.on_tick(8, pose(1.0F), 60.0F);
    history.on_tick(9, pose(2.0F), 70.0F, CutHint::certain);
    const CameraShot shot = shot_at(history, 9, 0.25F);
    CHECK(shot.transform.trans.at(0) == Approx(2.0F));
    CHECK(shot.fov == Approx(70.0F));
}

TEST_CASE("CameraHistory blends a possible cut that continues the camera's path",
          "[nfs-rivals][tick-camera]") {
    CameraHistory history;
    history.on_tick(7, pose(0.0F), 60.0F);
    history.on_tick(8, pose(1.0F), 60.0F);
    history.on_tick(9, pose(2.03F), 60.0F, CutHint::possible);
    CHECK(shot_at(history, 9, 0.25F).transform.trans.at(0) == Approx(1.2575F));
}

TEST_CASE("CameraHistory snaps a possible cut that moves the camera off its path",
          "[nfs-rivals][tick-camera]") {
    CameraHistory history;
    history.on_tick(7, pose(0.0F), 60.0F);
    history.on_tick(8, pose(1.0F), 60.0F);
    history.on_tick(9, pose(3.5F), 60.0F, CutHint::possible);
    CHECK(shot_at(history, 9, 0.25F).transform.trans.at(0) == Approx(3.5F));
}

TEST_CASE("CameraHistory snaps a possible cut that turns the camera", "[nfs-rivals][tick-camera]") {
    CameraHistory history;
    history.on_tick(7, pose(0.0F), 60.0F);
    history.on_tick(8, pose(1.0F), 60.0F);
    history.on_tick(9, pose(2.0F, 0.35F), 60.0F, CutHint::possible);
    CHECK(shot_at(history, 9, 0.25F).transform.forward.at(0) == Approx(std::sin(0.35F)));
}

TEST_CASE("CameraHistory snaps a possible cut it cannot judge", "[nfs-rivals][tick-camera]") {
    CameraHistory history;
    history.on_tick(7, pose(0.0F), 60.0F);
    history.on_tick(8, pose(1.0F), 60.0F, CutHint::possible);
    CHECK(shot_at(history, 8, 0.25F).transform.trans.at(0) == Approx(1.0F));
}

TEST_CASE("CameraHistory has nothing to show once the camera stops ticking",
          "[nfs-rivals][tick-camera]") {
    CameraHistory history;
    history.on_tick(7, pose(0.0F), 60.0F);
    history.on_tick(8, pose(1.0F), 60.0F);
    CHECK_FALSE(history.frame(9, 0.5F).has_value());
}

TEST_CASE("CameraHistory starts a cut from where its subject is drawn",
          "[nfs-rivals][tick-camera]") {
    // The shot was taken with the car at x = 10; the car is drawn from x = 8 at the start of the
    // tick, so the shot starts 2 m back and reaches its own place as the car does.
    CameraHistory history;
    history.on_tick(7, pose(0.0F), 60.0F);
    history.on_tick(8, pose(13.0F), 60.0F, CutHint::certain);
    CHECK(history.anchor(pose(10.0F), pose(8.0F)));
    CHECK(shot_at(history, 8, 0.0F).transform.trans.at(0) == Approx(11.0F));
    CHECK(shot_at(history, 8, 0.5F).transform.trans.at(0) == Approx(12.0F));
    CHECK(shot_at(history, 8, 1.0F).transform.trans.at(0) == Approx(13.0F));
}

TEST_CASE("CameraHistory turns an anchored cut with its subject", "[nfs-rivals][tick-camera]") {
    CameraHistory         history;
    const LinearTransform from = pose(10.0F, 0.3F);
    const LinearTransform to   = pose(9.0F, 0.1F);
    history.on_tick(8, pose(12.0F, 0.5F), 60.0F, CutHint::certain);
    history.anchor(from, to);
    const LinearTransform expected = games::nfs::rivals::rebase(pose(12.0F, 0.5F), from, to);
    const LinearTransform start    = shot_at(history, 8, 0.0F).transform;
    CHECK(start.trans.at(0) == Approx(expected.trans.at(0)).margin(1e-4));
    CHECK(start.trans.at(2) == Approx(expected.trans.at(2)).margin(1e-4));
    CHECK(start.forward.at(0) == Approx(expected.forward.at(0)).margin(1e-5));
    CHECK(start.forward.at(2) == Approx(expected.forward.at(2)).margin(1e-5));
}

TEST_CASE("CameraHistory continues from an anchored cut into the next tick",
          "[nfs-rivals][tick-camera]") {
    CameraHistory history;
    history.on_tick(8, pose(13.0F), 60.0F, CutHint::certain);
    history.anchor(pose(10.0F), pose(8.0F));
    history.on_tick(9, pose(15.0F), 60.0F);
    CHECK(shot_at(history, 9, 0.0F).transform.trans.at(0) == Approx(13.0F));
    CHECK(shot_at(history, 9, 0.5F).transform.trans.at(0) == Approx(14.0F));
}

TEST_CASE("CameraHistory only anchors a cut", "[nfs-rivals][tick-camera]") {
    CameraHistory history;
    history.on_tick(7, pose(0.0F), 60.0F);
    history.on_tick(8, pose(2.0F), 60.0F);
    CHECK_FALSE(history.anchor(pose(10.0F), pose(8.0F)));
    CHECK(shot_at(history, 8, 0.0F).transform.trans.at(0) == Approx(0.0F));
}

TEST_CASE("CameraHistory does not anchor a cut on a subject that jumped",
          "[nfs-rivals][tick-camera]") {
    CameraHistory history;
    history.on_tick(8, pose(13.0F), 60.0F, CutHint::certain);
    CHECK_FALSE(history.anchor(pose(40.0F), pose(8.0F)));
    CHECK(shot_at(history, 8, 0.0F).transform.trans.at(0) == Approx(13.0F));
}
