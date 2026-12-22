#include <catch2/catch_test_macros.hpp>

#include "games/nfs/rivals/structs.hpp"

namespace fb = games::nfs::rivals::fb;

TEST_CASE("generated structs keep the reflected sizes", "[nfs-rivals][structs]") {
    STATIC_REQUIRE(sizeof(fb::GameTimeSettings) == 0x58);
}
