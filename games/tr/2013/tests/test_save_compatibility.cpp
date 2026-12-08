#include <catch2/catch_test_macros.hpp>

#include "games/tr/2013/hooks/save_compatibility.hpp"

using games::tr::tr2013::accept_reinflated;
using games::tr::tr2013::cloud_needs_slot_info;

TEST_CASE("accept_reinflated takes only a clean inflate of the state plus 40 bytes",
          "[tr2013][save]") {
    CHECK(accept_reinflated(0, 1040, 1000));
    CHECK_FALSE(accept_reinflated(0, 1039, 1000));
    CHECK_FALSE(accept_reinflated(0, 1041, 1000));
    CHECK_FALSE(accept_reinflated(-5, 1040, 1000));
}

TEST_CASE("cloud_needs_slot_info fills only a save that inflated to the state size",
          "[tr2013][save]") {
    CHECK(cloud_needs_slot_info(1000, 40, 1000));
    CHECK_FALSE(cloud_needs_slot_info(1000, 40, 1040));
    CHECK_FALSE(cloud_needs_slot_info(1000, 0, 1000));
    CHECK_FALSE(cloud_needs_slot_info(1000, 40, 999));
}
