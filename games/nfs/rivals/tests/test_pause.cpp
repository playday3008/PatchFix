#include <optional>

#include <catch2/catch_test_macros.hpp>

#include "games/nfs/rivals/hooks/pause.hpp"

using games::nfs::rivals::PauseLatch;

TEST_CASE("PauseLatch sets the flag when pause is wanted", "[nfs-rivals][pause]") {
    PauseLatch latch;
    CHECK(latch.update(true, false) == true);
}

TEST_CASE("PauseLatch leaves a flag that is already set", "[nfs-rivals][pause]") {
    PauseLatch latch;
    CHECK_FALSE(latch.update(true, true).has_value());
}

TEST_CASE("PauseLatch clears the flag it holds once pause is no longer wanted",
          "[nfs-rivals][pause]") {
    PauseLatch latch;
    CHECK(latch.update(true, false) == true);
    CHECK(latch.update(false, true) == false);
    CHECK_FALSE(latch.update(false, false).has_value());
}

TEST_CASE("PauseLatch does not clear a flag it never set", "[nfs-rivals][pause]") {
    PauseLatch latch;
    CHECK_FALSE(latch.update(false, true).has_value());
    CHECK_FALSE(latch.update(false, false).has_value());
}

TEST_CASE("PauseLatch holds a flag that was already set when pause became wanted",
          "[nfs-rivals][pause]") {
    PauseLatch latch;
    CHECK_FALSE(latch.update(true, true).has_value());
    CHECK(latch.update(false, true) == false);
}

TEST_CASE("PauseLatch releases on the next frame after being switched off", "[nfs-rivals][pause]") {
    PauseLatch latch;
    CHECK(latch.update(true, false) == true);
    CHECK_FALSE(latch.update(true, true).has_value());
    CHECK(latch.update(false, true) == false);
}

TEST_CASE("PauseLatch gives up a pause the engine cleared while the menu stays open",
          "[nfs-rivals][pause]") {
    PauseLatch latch;
    CHECK(latch.update(true, false) == true);
    CHECK_FALSE(latch.update(true, false).has_value());
    CHECK_FALSE(latch.update(true, false).has_value());
    CHECK_FALSE(latch.update(false, false).has_value());
    CHECK_FALSE(latch.update(false, true).has_value());
}

TEST_CASE("PauseLatch pauses again when the menu opens again after an engine clear",
          "[nfs-rivals][pause]") {
    PauseLatch latch;
    CHECK(latch.update(true, false) == true);
    CHECK_FALSE(latch.update(true, false).has_value());
    CHECK_FALSE(latch.update(false, false).has_value());
    CHECK(latch.update(true, false) == true);
}
