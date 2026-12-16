#include <cstdint>

#include <array>
#include <optional>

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

// `mov eax, [reg+54h]` right after the cloud read's inflate names the register holding the
// request: edi on Steam, esi on GOG.
TEST_CASE("cloud_request_register yields the base register of the slot load", "[tr2013][save]") {
    using games::tr::tr2013::cloud_request_register;
    using Code = std::array<std::uint8_t, 3>;
    CHECK(cloud_request_register(Code {0x8B, 0x47, 0x54}) == 7); // Steam: mov eax, [edi+54h]
    CHECK(cloud_request_register(Code {0x8B, 0x46, 0x54}) == 6); // GOG: mov eax, [esi+54h]
}

TEST_CASE("cloud_request_register rejects any other instruction", "[tr2013][save]") {
    using games::tr::tr2013::cloud_request_register;
    using Code = std::array<std::uint8_t, 3>;
    CHECK(cloud_request_register(Code {0x8B, 0x47, 0x50}) == std::nullopt); // another field
    CHECK(cloud_request_register(Code {0x8D, 0x47, 0x54}) == std::nullopt); // lea
    CHECK(cloud_request_register(Code {0x8B, 0x07, 0x54}) == std::nullopt); // no displacement
    CHECK(cloud_request_register(Code {0x8B, 0x44, 0x24}) == std::nullopt); // SIB byte follows
    CHECK(cloud_request_register(Code {0x8B, 0x57, 0x54}) == std::nullopt); // loads into edx
}
