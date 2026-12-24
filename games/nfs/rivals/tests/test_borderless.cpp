#include <catch2/catch_test_macros.hpp>

#include "games/nfs/rivals/hooks/borderless.hpp"

using games::nfs::rivals::borderless_follows_move;

TEST_CASE("borderless_follows_move follows a move that keeps the size",
          "[nfs-rivals][borderless]") {
    CHECK(borderless_follows_move(false, true, 0, 0, 2560, 1440));
    CHECK(borderless_follows_move(false, false, 2560, 1440, 2560, 1440));
}

TEST_CASE("borderless_follows_move keeps the monitor on a resize or no move",
          "[nfs-rivals][borderless]") {
    // The game's resolution change: MoveWindow(hwnd, 0, 0, w, h) at another size.
    CHECK_FALSE(borderless_follows_move(false, false, 1920, 1080, 2560, 1440));
    CHECK_FALSE(borderless_follows_move(false, false, 2560, 1080, 2560, 1440));
    CHECK_FALSE(borderless_follows_move(true, false, 1920, 1080, 2560, 1440));
    CHECK_FALSE(borderless_follows_move(true, true, 0, 0, 2560, 1440));
}
