#include <array>

#include <catch2/catch_test_macros.hpp>

#include "games/nfs/rivals/hooks/listener_offset.hpp"

using games::nfs::rivals::OffsetHold;

namespace {
    using Vec = std::array<float, 3>;

    constexpr Vec k_hood {0.0F, 0.0F, -3.5F};
    constexpr Vec k_zero {0.0F, 0.0F, 0.0F};
} // namespace

TEST_CASE("Listener offset: the first update passes the offset through", "[nfs-rivals][listener]") {
    OffsetHold hold;
    CHECK(hold.apply(100, k_hood) == k_hood);
}

TEST_CASE("Listener offset: an update without a tick gets the last tick's offset",
          "[nfs-rivals][listener]") {
    OffsetHold hold;
    hold.apply(100, k_hood);
    CHECK(hold.apply(100, k_zero) == k_hood);
    CHECK(hold.apply(100, k_zero) == k_hood);
}

TEST_CASE("Listener offset: one tick passes its offset through", "[nfs-rivals][listener]") {
    OffsetHold hold;
    hold.apply(100, k_zero);
    CHECK(hold.apply(101, k_hood) == k_hood);
}

TEST_CASE("Listener offset: several ticks give one tick's offset", "[nfs-rivals][listener]") {
    OffsetHold hold;
    hold.apply(100, k_hood);
    CHECK(hold.apply(103, Vec {3.0F, -6.0F, -10.5F}) == Vec {1.0F, -2.0F, -3.5F});
    CHECK(hold.apply(103, k_zero) == Vec {1.0F, -2.0F, -3.5F});
}

TEST_CASE("Listener offset: the tick counter wraps", "[nfs-rivals][listener]") {
    OffsetHold hold;
    hold.apply(0xFFFFFFFFU, k_hood);
    CHECK(hold.apply(1, Vec {0.0F, 0.0F, -7.0F}) == k_hood);
}

TEST_CASE("Listener offset: leaving the view releases it", "[nfs-rivals][listener]") {
    OffsetHold hold;
    hold.apply(100, k_hood);
    CHECK(hold.apply(101, k_zero) == k_zero);
    CHECK(hold.apply(101, k_zero) == k_zero);
}

TEST_CASE("Listener offset: a reset makes the next update the first", "[nfs-rivals][listener]") {
    OffsetHold hold;
    hold.apply(100, k_hood);
    hold.reset();
    CHECK(hold.apply(500, k_hood) == k_hood);
}
