#include <cmath>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "games/nfs/rivals/hooks/map_cursor.hpp"

using Catch::Approx;
using games::nfs::rivals::frames_retained;
using games::nfs::rivals::frames_impulse_gain;

namespace {
    /// Runs `frames` whole 30 FPS frames of `v = v * (1 - friction) + impulse`.
    auto run_frames(float v, float friction, float impulse, int frames) -> float {
        for (int i = 0; i < frames; ++i) {
            v = (v * (1.0F - friction)) + impulse;
        }
        return v;
    }

    /// One update covering `frames` (possibly fractional) frames, as the hook makes it.
    auto run_once(float v, float friction, float impulse, float frames) -> float {
        return (v * frames_retained(friction, frames)) +
               (impulse * frames_impulse_gain(friction, frames));
    }
} // namespace

TEST_CASE("one frame's worth matches the game's own step", "[nfs-rivals][map-cursor]") {
    CHECK(frames_retained(0.2F, 1.0F) == Approx(0.8F));
    CHECK(frames_impulse_gain(0.2F, 1.0F) == Approx(1.0F));
}

TEST_CASE("one update over several frames equals that many 30 FPS frames",
          "[nfs-rivals][map-cursor]") {
    CHECK(run_once(5.0F, 0.2F, 3.0F, 4.0F) == Approx(run_frames(5.0F, 0.2F, 3.0F, 4)));
}

TEST_CASE("fractional updates add up to whole frames", "[nfs-rivals][map-cursor]") {
    float v = 5.0F;
    for (int i = 0; i < 8; ++i) {
        v = run_once(v, 0.2F, 3.0F, 0.25F);
    }
    CHECK(v == Approx(run_frames(5.0F, 0.2F, 3.0F, 2)));
}

TEST_CASE("without friction the impulse adds up per frame", "[nfs-rivals][map-cursor]") {
    CHECK(frames_retained(0.0F, 0.25F) == Approx(1.0F));
    CHECK(frames_impulse_gain(0.0F, 0.25F) == Approx(0.25F));
}

TEST_CASE("full friction keeps only the latest impulse", "[nfs-rivals][map-cursor]") {
    CHECK(frames_retained(1.0F, 0.25F) == Approx(0.0F));
    CHECK(frames_impulse_gain(1.0F, 0.25F) == Approx(1.0F));
}

TEST_CASE("frames_impulse_gain with friction above 1 keeps one frame's impulse",
          "[nfs-rivals][map-cursor]") {
    CHECK(frames_impulse_gain(1.5F, 3.0F) == Approx(1.0F));
    CHECK(frames_impulse_gain(1.0F, 3.0F) == Approx(1.0F));
}

TEST_CASE("no time passing changes nothing", "[nfs-rivals][map-cursor]") {
    CHECK(frames_retained(0.2F, 0.0F) == Approx(1.0F));
    CHECK(frames_impulse_gain(0.2F, 0.0F) == Approx(0.0F));
    CHECK(frames_impulse_gain(1.0F, 0.0F) == Approx(0.0F));
}

TEST_CASE("friction above 1 still retains a finite share in [0, 1]", "[nfs-rivals][map-cursor]") {
    for (const float frames : {0.25F, 1.0F, 2.5F}) {
        const float r = frames_retained(1.5F, frames);
        CHECK(std::isfinite(r));
        CHECK(r >= 0.0F);
        CHECK(r <= 1.0F);
    }
}
