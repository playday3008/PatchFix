#include <cstdint>

#include <array>
#include <optional>

#include <catch2/catch_test_macros.hpp>

#include "games/tr/2013/hooks/cinematic_aspect.hpp"

using games::tr::tr2013::vtable_slot_register;

namespace {
    using Code = std::array<std::uint8_t, 3>;
} // namespace

// `mov reg, [reg2+8]`, the load of PCGameShell's GetAspectRatio vtable slot.
TEST_CASE("vtable slot load yields its destination register", "[tr2013][cinematic]") {
    CHECK(vtable_slot_register(Code {0x8B, 0x40, 0x08}) == 0); // Steam/Epic: mov eax, [eax+8]
    CHECK(vtable_slot_register(Code {0x8B, 0x50, 0x08}) == 2); // GOG: mov edx, [eax+8]
}

// The hook rewrites the destination register, and a mid-hook must not move the stack pointer.
TEST_CASE("load into esp is rejected", "[tr2013][cinematic]") {
    CHECK(vtable_slot_register(Code {0x8B, 0x60, 0x08}) == std::nullopt); // mov esp, [eax+8]
}

TEST_CASE("load from another vtable slot is rejected", "[tr2013][cinematic]") {
    CHECK(vtable_slot_register(Code {0x8B, 0x40, 0x0C}) == std::nullopt);
}

TEST_CASE("lea is not a vtable slot load", "[tr2013][cinematic]") {
    CHECK(vtable_slot_register(Code {0x8D, 0x40, 0x08}) == std::nullopt);
}

// rm=4 means a SIB byte follows, so the third byte is not the displacement.
TEST_CASE("load through a SIB byte is rejected", "[tr2013][cinematic]") {
    CHECK(vtable_slot_register(Code {0x8B, 0x44, 0x24}) == std::nullopt);
}

TEST_CASE("load without an 8-bit displacement is rejected", "[tr2013][cinematic]") {
    CHECK(vtable_slot_register(Code {0x8B, 0x00, 0x08}) == std::nullopt);
}
