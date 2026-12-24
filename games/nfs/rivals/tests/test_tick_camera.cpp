#include <cmath>
#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <optional>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "games/nfs/rivals/hooks/tick_camera.hpp"
#include "games/nfs/rivals/transform_interp.hpp"

using Catch::Approx;
using Catch::Matchers::WithinULP;
using games::nfs::rivals::CameraCadence;
using games::nfs::rivals::CameraHistory;
using games::nfs::rivals::CameraShot;
using games::nfs::rivals::cinebot_step_dt;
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

    // The shot `history` shows `t` of the way through sim tick `tick` at 30 Hz, where every tick
    // is a camera step and the playback delay is one tick, so `t` blends from the shot before
    // `tick` to the one on it. The shot must exist.
    auto shot_at(const CameraHistory &history, std::uint64_t tick, float t) -> CameraShot {
        const auto shot =
            history.frame(tick, static_cast<double>(tick) + static_cast<double>(t), 1);
        REQUIRE(shot.has_value());
        return shot.value_or(CameraShot {});
    }
} // namespace

TEST_CASE("CameraHistory has nothing to show before a tick", "[nfs-rivals][tick-camera]") {
    const CameraHistory history;
    CHECK_FALSE(history.frame(0, 0.5, 1).has_value());
}

TEST_CASE("CameraHistory shows the only shot it has", "[nfs-rivals][tick-camera]") {
    CameraHistory history;
    history.on_tick(7, 7, pose(2.0F), 60.0F);
    const CameraShot shot = shot_at(history, 7, 0.5F);
    CHECK(shot.transform.trans.at(0) == Approx(2.0F));
    CHECK(shot.fov == Approx(60.0F));
}

TEST_CASE("CameraHistory blends the shots of two consecutive ticks", "[nfs-rivals][tick-camera]") {
    CameraHistory history;
    history.on_tick(7, 7, pose(0.0F), 60.0F);
    history.on_tick(8, 8, pose(2.0F, 0.2F), 70.0F);
    const CameraShot shot = shot_at(history, 8, 0.25F);
    CHECK(shot.transform.trans.at(0) == Approx(0.5F));
    CHECK(shot.transform.forward.at(0) == Approx(std::sin(0.05F)).margin(1e-5));
    CHECK(shot.fov == Approx(62.5F));
}

TEST_CASE("CameraHistory snaps when the camera missed a tick", "[nfs-rivals][tick-camera]") {
    CameraHistory history;
    history.on_tick(7, 7, pose(0.0F), 60.0F);
    history.on_tick(9, 9, pose(2.0F), 70.0F);
    const CameraShot shot = shot_at(history, 9, 0.25F);
    CHECK(shot.transform.trans.at(0) == Approx(2.0F));
    CHECK(shot.fov == Approx(70.0F));
}

TEST_CASE("CameraHistory snaps across a cut", "[nfs-rivals][tick-camera]") {
    CameraHistory history;
    history.on_tick(7, 7, pose(0.0F), 60.0F);
    history.on_tick(8, 8, pose(50.0F), 60.0F);
    const CameraShot shot = shot_at(history, 8, 0.25F);
    CHECK(shot.transform.trans.at(0) == Approx(50.0F));
}

TEST_CASE("CameraHistory snaps when told the shot is a cut", "[nfs-rivals][tick-camera]") {
    CameraHistory history;
    history.on_tick(7, 7, pose(0.0F), 60.0F);
    history.on_tick(8, 8, pose(1.0F), 60.0F);
    history.on_tick(9, 9, pose(2.0F), 70.0F, CutHint::certain);
    const CameraShot shot = shot_at(history, 9, 0.25F);
    CHECK(shot.transform.trans.at(0) == Approx(2.0F));
    CHECK(shot.fov == Approx(70.0F));
}

TEST_CASE("CameraHistory blends a possible cut that continues the camera's path",
          "[nfs-rivals][tick-camera]") {
    CameraHistory history;
    history.on_tick(7, 7, pose(0.0F), 60.0F);
    history.on_tick(8, 8, pose(1.0F), 60.0F);
    history.on_tick(9, 9, pose(2.03F), 60.0F, CutHint::possible);
    CHECK(shot_at(history, 9, 0.25F).transform.trans.at(0) == Approx(1.2575F));
}

TEST_CASE("CameraHistory snaps a possible cut that moves the camera off its path",
          "[nfs-rivals][tick-camera]") {
    CameraHistory history;
    history.on_tick(7, 7, pose(0.0F), 60.0F);
    history.on_tick(8, 8, pose(1.0F), 60.0F);
    history.on_tick(9, 9, pose(3.5F), 60.0F, CutHint::possible);
    CHECK(shot_at(history, 9, 0.25F).transform.trans.at(0) == Approx(3.5F));
}

TEST_CASE("CameraHistory snaps a possible cut that turns the camera", "[nfs-rivals][tick-camera]") {
    CameraHistory history;
    history.on_tick(7, 7, pose(0.0F), 60.0F);
    history.on_tick(8, 8, pose(1.0F), 60.0F);
    history.on_tick(9, 9, pose(2.0F, 0.35F), 60.0F, CutHint::possible);
    CHECK(shot_at(history, 9, 0.25F).transform.forward.at(0) == Approx(std::sin(0.35F)));
}

TEST_CASE("CameraHistory snaps a possible cut it cannot judge", "[nfs-rivals][tick-camera]") {
    CameraHistory history;
    history.on_tick(7, 7, pose(0.0F), 60.0F);
    history.on_tick(8, 8, pose(1.0F), 60.0F, CutHint::possible);
    CHECK(shot_at(history, 8, 0.25F).transform.trans.at(0) == Approx(1.0F));
}

TEST_CASE("CameraHistory has nothing to show once the camera stops ticking",
          "[nfs-rivals][tick-camera]") {
    CameraHistory history;
    history.on_tick(7, 7, pose(0.0F), 60.0F);
    history.on_tick(8, 8, pose(1.0F), 60.0F);
    CHECK_FALSE(history.frame(9, 9.5, 1).has_value());
}

TEST_CASE("CameraHistory starts a cut from where its subject is drawn",
          "[nfs-rivals][tick-camera]") {
    // The shot was taken with the car at x = 10; the car is drawn from x = 8 at the start of the
    // tick, so the shot starts 2 m back and reaches its own place as the car does.
    CameraHistory history;
    history.on_tick(7, 7, pose(0.0F), 60.0F);
    history.on_tick(8, 8, pose(13.0F), 60.0F, CutHint::certain);
    CHECK(history.anchor(pose(10.0F), pose(8.0F)));
    CHECK(shot_at(history, 8, 0.0F).transform.trans.at(0) == Approx(11.0F));
    CHECK(shot_at(history, 8, 0.5F).transform.trans.at(0) == Approx(12.0F));
    CHECK(shot_at(history, 8, 1.0F).transform.trans.at(0) == Approx(13.0F));
}

TEST_CASE("CameraHistory turns an anchored cut with its subject", "[nfs-rivals][tick-camera]") {
    CameraHistory         history;
    const LinearTransform from = pose(10.0F, 0.3F);
    const LinearTransform to   = pose(9.0F, 0.1F);
    history.on_tick(8, 8, pose(12.0F, 0.5F), 60.0F, CutHint::certain);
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
    history.on_tick(8, 8, pose(13.0F), 60.0F, CutHint::certain);
    history.anchor(pose(10.0F), pose(8.0F));
    history.on_tick(9, 9, pose(15.0F), 60.0F);
    CHECK(shot_at(history, 9, 0.0F).transform.trans.at(0) == Approx(13.0F));
    CHECK(shot_at(history, 9, 0.5F).transform.trans.at(0) == Approx(14.0F));
}

TEST_CASE("CameraHistory only anchors a cut", "[nfs-rivals][tick-camera]") {
    CameraHistory history;
    history.on_tick(7, 7, pose(0.0F), 60.0F);
    history.on_tick(8, 8, pose(2.0F), 60.0F);
    CHECK_FALSE(history.anchor(pose(10.0F), pose(8.0F)));
    CHECK(shot_at(history, 8, 0.0F).transform.trans.at(0) == Approx(0.0F));
}

TEST_CASE("CameraHistory does not anchor a cut on a subject that jumped",
          "[nfs-rivals][tick-camera]") {
    CameraHistory history;
    history.on_tick(8, 8, pose(13.0F), 60.0F, CutHint::certain);
    CHECK_FALSE(history.anchor(pose(40.0F), pose(8.0F)));
    CHECK(shot_at(history, 8, 0.0F).transform.trans.at(0) == Approx(13.0F));
}

TEST_CASE("CameraHistory anchors a cut one playback delay before it", "[nfs-rivals][tick-camera]") {
    // At 60 Hz the cameras step every second tick and play back two ticks behind: the cut taken on
    // tick 8 blends from its anchored start, carried back with the car, over ticks 8 and 9.
    CameraHistory history;
    history.on_tick(3, 6, pose(0.0F), 60.0F);
    history.on_tick(4, 8, pose(13.0F), 60.0F, CutHint::certain);
    CHECK(history.anchor(pose(10.0F), pose(8.0F)));
    const auto start = history.frame(4, 8.0, 2);
    const auto half  = history.frame(4, 9.0, 2);
    REQUIRE(start.has_value());
    REQUIRE(half.has_value());
    CHECK(start.value_or(CameraShot {}).transform.trans.at(0) == Approx(11.0F));
    CHECK(half.value_or(CameraShot {}).transform.trans.at(0) == Approx(12.0F));
}

TEST_CASE("CameraHistory newest shows the latest shot", "[nfs-rivals][tick-camera]") {
    CameraHistory history;
    CHECK_FALSE(history.newest().has_value());
    history.on_tick(7, 14, pose(1.0F), 60.0F);
    history.on_tick(8, 16, pose(2.0F, 0.2F), 70.0F);
    const auto shot = history.newest();
    REQUIRE(shot.has_value());
    const CameraShot newest   = shot.value_or(CameraShot {});
    const auto       expected = pose(2.0F, 0.2F);
    CHECK(newest.transform.trans == expected.trans);
    CHECK(newest.transform.forward == expected.forward);
    CHECK(newest.fov == Approx(70.0F));
}

TEST_CASE("leaves_path uses the real gaps", "[nfs-rivals][tick-camera]") {
    // A subject at 1 m a tick, shot on ticks 0, 2 and 3.
    CHECK_FALSE(games::nfs::rivals::leaves_path(pose(0.0F), pose(2.0F), pose(3.0F), 2.0F, 1.0F));
    LinearTransform aside = pose(3.0F);
    aside.trans.at(2)     = 1.0F;
    CHECK(games::nfs::rivals::leaves_path(pose(0.0F), pose(2.0F), aside, 2.0F, 1.0F));
}

TEST_CASE("CameraCadence steps the cameras on every 30 Hz tick", "[nfs-rivals][tick-camera]") {
    constexpr float tick = 1.0F / 30.0F;
    CameraCadence   cadence;
    for (int i = 0; i < 5; ++i) {
        CHECK(cadence.on_tick(tick));
        CHECK(cadence.span() == Approx(tick));
    }
}

TEST_CASE("CameraCadence steps the cameras on every second 60 Hz tick",
          "[nfs-rivals][tick-camera]") {
    constexpr float tick = 1.0F / 60.0F;
    CameraCadence   cadence;
    CHECK_FALSE(cadence.on_tick(tick));
    CHECK(cadence.on_tick(tick));
    CHECK(cadence.span() == Approx(1.0F / 30.0F));
    CHECK_FALSE(cadence.on_tick(tick));
    CHECK(cadence.on_tick(tick));
}

TEST_CASE("CameraCadence keeps 30 steps a second at a rate it does not divide",
          "[nfs-rivals][tick-camera]") {
    constexpr float tick = 1.0F / 45.0F;
    CameraCadence   cadence;
    int             steps = 0;
    for (int i = 0; i < 90; ++i) {
        steps += cadence.on_tick(tick) ? 1 : 0;
    }
    CHECK(steps >= 59);
    CHECK(steps <= 60);
}

TEST_CASE("CameraCadence steps on every tick below 30 Hz", "[nfs-rivals][tick-camera]") {
    constexpr float tick = 1.0F / 20.0F;
    CameraCadence   cadence;
    for (int i = 0; i < 100; ++i) {
        CHECK(cadence.on_tick(tick));
        CHECK(cadence.span() == Approx(tick));
    }
}

TEST_CASE("CameraCadence delay_ticks", "[nfs-rivals][tick-camera]") {
    CHECK(CameraCadence::delay_ticks(1.0F / 30.0F) == 1);
    CHECK(CameraCadence::delay_ticks(1.0F / 60.0F) == 2);
    CHECK(CameraCadence::delay_ticks(1.0F / 45.0F) == 2);
    CHECK(CameraCadence::delay_ticks(1.0F / 50.0F) == 2);
    CHECK(CameraCadence::delay_ticks(1.0F / 144.0F) == 5);
    CHECK(CameraCadence::delay_ticks(1.0F / 20.0F) == 1);
}

namespace {
    // One rendered frame: the x the camera shows, and the x the blend of the last two shots by
    // the sim time since the latest one, as shown before playback at a fixed delay, would show.
    struct PlayedFrame {
        double time {};
        float  shown {};
        float  today {};
    };

    // Runs the cameras at `rate` Hz for `seconds` of sim time, rendering frames at `fps`, on a
    // subject moving at 1 unit per sim second along x that each camera step shoots where it is.
    auto play(int rate, double fps, double seconds) -> std::vector<PlayedFrame> {
        const float   tick = 1.0F / static_cast<float>(rate);
        CameraCadence cadence;
        CameraHistory history;
        std::uint64_t step  = 0;
        std::uint64_t ticks = 0;
        // Today's blend: the last two shots and the sim time since the latest and between them.
        float prev  = 0.0F;
        float curr  = 0.0F;
        float since = 0.0F;
        float span  = 1.0F / 30.0F;

        std::vector<PlayedFrame> frames;
        const auto               count = static_cast<std::uint64_t>(seconds * fps);
        for (std::uint64_t i = 0; i < count; ++i) {
            const double time   = static_cast<double>(i) / fps;
            const double at     = time * rate;
            const auto   target = static_cast<std::uint64_t>(std::floor(at));
            const auto   factor = static_cast<float>(at - std::floor(at));
            while (ticks < target) {
                ++ticks;
                since += tick;
                if (!cadence.on_tick(tick)) {
                    continue;
                }
                ++step;
                const float x = static_cast<float>(ticks) * tick;
                history.on_tick(step, ticks, pose(x), 60.0F);
                prev  = step == 1 ? x : curr;
                curr  = x;
                span  = since;
                since = 0.0F;
            }
            const auto shot =
                history.frame(step,
                              static_cast<double>(ticks) + static_cast<double>(factor),
                              CameraCadence::delay_ticks(tick));
            if (!shot) {
                continue;
            }
            const float blend = std::clamp((since + (factor * tick)) / span, 0.0F, 1.0F);
            frames.push_back({
                .time  = time,
                .shown = shot.value_or(CameraShot {}).transform.trans.at(0),
                .today = prev + ((curr - prev) * blend),
            });
        }
        return frames;
    }

    // Checks one frame's advance of the shown x over the previous frame against a frame's travel
    // at the subject's speed: never back, never much more, and once `settled` never much less.
    void check_advance(float advance, float frame_time, bool settled) {
        CHECK(advance >= 0.0F);
        CHECK(advance <= (frame_time * 1.05F) + 1e-4F);
        if (settled) {
            CHECK(advance >= (frame_time * 0.95F) - 1e-4F);
        }
    }

    // Checks that the shown x moves on with the frames at the subject's speed, settled after the
    // first second.
    void check_smooth(const std::vector<PlayedFrame> &frames, double fps) {
        REQUIRE(frames.size() > 2);
        const auto frame_time = static_cast<float>(1.0 / fps);
        for (std::size_t i = 1; i < frames.size(); ++i) {
            INFO("frame " << i << " at " << frames.at(i).time << " s");
            check_advance(frames.at(i).shown - frames.at(i - 1).shown,
                          frame_time,
                          frames.at(i).time >= 1.0);
        }
    }
} // namespace

TEST_CASE("camera playback matches today's blend at 30 Hz", "[nfs-rivals][tick-camera]") {
    const auto frames = play(30, 144.0, 5.0);
    REQUIRE_FALSE(frames.empty());
    for (const auto &f : frames) {
        INFO("at " << f.time << " s");
        CHECK(f.shown == Approx(f.today).margin(1e-5));
    }
}

TEST_CASE("camera playback matches today's blend at 60 Hz", "[nfs-rivals][tick-camera]") {
    const auto frames = play(60, 144.0, 5.0);
    REQUIRE_FALSE(frames.empty());
    for (const auto &f : frames) {
        INFO("at " << f.time << " s");
        CHECK(f.shown == Approx(f.today).margin(1e-5));
    }
}

TEST_CASE("camera playback never stalls or jumps at uneven rates", "[nfs-rivals][tick-camera]") {
    for (const int rate : {45, 50, 100, 144}) {
        for (const double fps : {144.0, 40.0}) {
            INFO(rate << " Hz at " << fps << " FPS");
            check_smooth(play(rate, fps, 10.0), fps);
        }
    }
}

TEST_CASE("camera playback handles several ticks in one frame", "[nfs-rivals][tick-camera]") {
    INFO("60 Hz at 15 FPS");
    check_smooth(play(60, 15.0, 10.0), 15.0);
}

namespace {
    // Checks that the shown x never goes back and, once settled, stays within a quarter of one
    // tick's travel of a frame's travel at the subject's speed. With several ticks and a part of
    // one a frame, dropping the factor leaves it a half to two thirds of a tick off.
    void check_fractional_advance(int rate, double fps) {
        INFO(rate << " Hz at " << fps << " FPS");
        const auto frames = play(rate, fps, 10.0);
        REQUIRE(frames.size() > 2);
        const float tick_travel = 1.0F / static_cast<float>(rate);
        const auto  frame_time  = static_cast<float>(1.0 / fps);
        for (std::size_t i = 1; i < frames.size(); ++i) {
            INFO("frame " << i << " at " << frames.at(i).time << " s");
            const float advance = frames.at(i).shown - frames.at(i - 1).shown;
            CHECK(advance >= 0.0F);
            // The first second is the camera settling onto its delayed playback.
            if (frames.at(i).time >= 1.0) {
                CHECK(std::abs(advance - frame_time) <= tick_travel * 0.25F);
            }
        }
    }
} // namespace

TEST_CASE("camera playback moves on with a nonzero factor and several ticks a frame",
          "[nfs-rivals][tick-camera]") {
    // 105 Hz at 30 FPS: 3.5 ticks a frame, so the factor alternates between 0 and 0.5. 50 Hz at
    // 15 FPS: 3.33 ticks a frame, so the factor takes 0, 1/3 and 2/3.
    check_fractional_advance(105, 30.0);
    check_fractional_advance(50, 15.0);
}

namespace {
    // Checks that `history` shows x `x` and `fov` on step `step` at `frame_ticks`, delay two.
    void check_delay_two(
        const CameraHistory &history, std::uint64_t step, double frame_ticks, float x, float fov) {
        INFO("frame_ticks " << frame_ticks);
        const auto shot = history.frame(step, frame_ticks, 2);
        REQUIRE(shot.has_value());
        CHECK(shot.value_or(CameraShot {}).transform.trans.at(0) == Approx(x));
        CHECK(shot.value_or(CameraShot {}).fov == Approx(fov));
    }
} // namespace

TEST_CASE("CameraHistory clamps to the snapped shot, then blends from it, at a delay of two",
          "[nfs-rivals][tick-camera]") {
    CameraHistory history;
    history.on_tick(7, 7, pose(0.0F), 60.0F);
    history.on_tick(9, 9, pose(2.0F), 70.0F);
    // Alone after the snap, the snapped shot is shown at any moment.
    for (const double frame_ticks : {9.0, 9.25, 9.5, 9.75, 10.0}) {
        check_delay_two(history, 9, frame_ticks, 2.0F, 70.0F);
    }

    // The next tick pairs with the snapped shot, and the shots before the snap are gone: a moment
    // before the snapped shot (frame_ticks - delay < 9) shows it exactly, later ones blend from
    // it to the new shot.
    history.on_tick(10, 10, pose(3.0F), 80.0F);
    for (const double frame_ticks : {10.0, 10.5, 11.0}) {
        check_delay_two(history, 10, frame_ticks, 2.0F, 70.0F);
    }
    check_delay_two(history, 10, 11.5, 2.5F, 75.0F);
}

TEST_CASE("frame_ticks adds the clamped factor to the latest sim tick",
          "[nfs-rivals][tick-camera]") {
    using games::nfs::rivals::frame_ticks;
    CHECK(frame_ticks(10, 0.25F, false) == Approx(10.25));
    CHECK(frame_ticks(10, -0.5F, false) == Approx(10.0));
    CHECK(frame_ticks(10, 1.5F, false) == Approx(11.0));
    CHECK(frame_ticks(10, std::nanf(""), false) == Approx(11.0));
}

TEST_CASE("frame_ticks holds at the end of the latest sim tick", "[nfs-rivals][tick-camera]") {
    using games::nfs::rivals::frame_ticks;
    CHECK(frame_ticks(10, 0.25F, true) == Approx(11.0));
    CHECK(frame_ticks(10, 0.0F, true) == Approx(11.0));
}

TEST_CASE("CameraHold holds while frozen and until the next sim tick",
          "[nfs-rivals][tick-camera]") {
    games::nfs::rivals::CameraHold hold;
    CHECK_FALSE(hold.on_frame(5, false));
    CHECK(hold.on_frame(5, true));
    CHECK(hold.on_frame(5, true));
    CHECK(hold.on_frame(5, false));
    CHECK_FALSE(hold.on_frame(6, false));
    CHECK_FALSE(hold.on_frame(6, false));
}

namespace {
    // One rendered frame of a run with a freeze: the x the camera shows, the latest sim tick and
    // whether the world was frozen on it.
    struct HeldFrame {
        double        time {};
        float         shown {};
        std::uint64_t tick {};
        bool          frozen {};
    };

    // As `play`, with the world frozen for real time [`from`, `to`): the client keeps ticking, so
    // the frame factor runs on, but no sim tick counts and the cameras are not evaluated. The
    // subject is where the latest sim tick left it while frozen. After the freeze, sim time picks
    // up where it stopped.
    auto play_frozen(int rate, double fps, double seconds, double from, double to)
        -> std::vector<HeldFrame> {
        const float                    tick = 1.0F / static_cast<float>(rate);
        CameraCadence                  cadence;
        CameraHistory                  history;
        games::nfs::rivals::CameraHold hold;
        std::uint64_t                  step  = 0;
        std::uint64_t                  ticks = 0;

        std::vector<HeldFrame> frames;
        const auto             count = static_cast<std::uint64_t>(seconds * fps);
        for (std::uint64_t i = 0; i < count; ++i) {
            const double time   = static_cast<double>(i) / fps;
            const bool   frozen = time >= from && time < to;
            double       sim    = time;
            if (frozen) {
                sim = from;
            } else if (time >= to) {
                sim = time - (to - from);
            }
            const double at     = (frozen ? time : sim) * rate;
            const auto   factor = static_cast<float>(at - std::floor(at));
            const auto   target = static_cast<std::uint64_t>(std::floor(sim * rate));
            while (!frozen && ticks < target) {
                ++ticks;
                if (!cadence.on_tick(tick)) {
                    continue;
                }
                ++step;
                history.on_tick(step, ticks, pose(static_cast<float>(ticks) * tick), 60.0F);
            }
            const bool held = hold.on_frame(ticks, frozen);
            const auto shot = history.frame(step,
                                            games::nfs::rivals::frame_ticks(ticks, factor, held),
                                            CameraCadence::delay_ticks(tick));
            if (!shot) {
                continue;
            }
            frames.push_back({
                .time   = time,
                .shown  = shot.value_or(CameraShot {}).transform.trans.at(0),
                .tick   = ticks,
                .frozen = frozen,
            });
        }
        return frames;
    }
} // namespace

namespace {
    // Checks a run with the world frozen for real time [`from`, `to`): the camera stands still
    // while frozen, and from the first frame after on moves on with the frames, settled a second
    // later.
    void check_held(const std::vector<HeldFrame> &frames, double fps, double to) {
        const auto           frame_time = static_cast<float>(1.0 / fps);
        std::optional<float> held;
        for (std::size_t i = 1; i < frames.size(); ++i) {
            const auto &f = frames.at(i);
            INFO("frame " << i << " at " << f.time << " s");
            if (f.frozen) {
                if (held) {
                    CHECK(f.shown == Approx(*held).margin(1e-5));
                }
                held = f.shown;
            } else if (f.time >= to) {
                check_advance(f.shown - frames.at(i - 1).shown, frame_time, f.time >= to + 1.0);
            }
        }
        CHECK(held.has_value());
    }
} // namespace

TEST_CASE("a camera held while frozen stays still and goes on without a jump",
          "[nfs-rivals][tick-camera]") {
    for (const int rate : {30, 60, 45}) {
        for (const double fps : {144.0, 40.0}) {
            INFO(rate << " Hz at " << fps << " FPS");
            check_held(play_frozen(rate, fps, 6.0, 2.013, 3.5), fps, 3.5);
        }
    }
}

TEST_CASE("a camera held while frozen at 30 Hz shows the newest shot",
          "[nfs-rivals][tick-camera]") {
    // At 30 Hz every tick is a camera step, so the newest shot is of the subject where the latest
    // sim tick left it, where it is drawn while frozen.
    const auto frames = play_frozen(30, 144.0, 3.0, 1.0, 2.0);
    bool       seen   = false;
    for (const auto &f : frames) {
        if (f.frozen) {
            INFO("at " << f.time << " s");
            CHECK(f.shown == Approx(static_cast<float>(f.tick) / 30.0F).margin(1e-5));
            seen = true;
        }
    }
    CHECK(seen);
}

namespace {
    // Cinebot's own clamp of the evaluation's time step.
    constexpr float k_cinebot_clamp = 0.033F;

    // The time step Cinebot evaluates with for a span of `dt` seconds.
    auto step_for(float dt) -> float {
        return cinebot_step_dt(dt, std::min(dt, k_cinebot_clamp));
    }
} // namespace

TEST_CASE("cinebot_step_dt keeps the clamp on a 30 Hz span", "[nfs-rivals][tick-camera]") {
    CHECK_THAT(step_for(1.0F / 30.0F), WithinULP(k_cinebot_clamp, 0));
}

TEST_CASE("cinebot_step_dt keeps the clamp on two 60 Hz ticks", "[nfs-rivals][tick-camera]") {
    CHECK_THAT(step_for((1.0F / 60.0F) + (1.0F / 60.0F)), WithinULP(k_cinebot_clamp, 0));
}

TEST_CASE("cinebot_step_dt uses spans longer than a camera step", "[nfs-rivals][tick-camera]") {
    for (const float dt : {2.0F / 45.0F, 5.0F / 144.0F, 1.0F / 20.0F}) {
        INFO("dt " << dt);
        CHECK_THAT(step_for(dt), WithinULP(dt, 0));
    }
}

TEST_CASE("cinebot_step_dt keeps a span under the clamp", "[nfs-rivals][tick-camera]") {
    CHECK_THAT(step_for(1.0F / 45.0F), WithinULP(1.0F / 45.0F, 0));
}
