#include <cstdint>

#include <array>
#include <optional>

#include <catch2/catch_test_macros.hpp>

#include "games/tr/2013/hooks/fov_scale.hpp"

using games::tr::tr2013::x87_fov_store_base;

namespace {
    using Code = std::array<std::uint8_t, 6>;
} // namespace

// GOG build: `fstp dword ptr [reg+0A0h]`, ModRM mod=10 reg=3 rm=base.
TEST_CASE("x87 FOV store yields its base register", "[tr2013][fov]") {
    CHECK(x87_fov_store_base(Code {0xD9, 0x98, 0xA0, 0x00, 0x00, 0x00}) == 0); // eax
    CHECK(x87_fov_store_base(Code {0xD9, 0x99, 0xA0, 0x00, 0x00, 0x00}) == 1); // ecx
    CHECK(x87_fov_store_base(Code {0xD9, 0x9E, 0xA0, 0x00, 0x00, 0x00}) == 6); // esi
}

// Steam and Epic: `movss dword ptr [eax+0A0h], xmm0` keeps the register path.
TEST_CASE("SSE FOV store is not an x87 store", "[tr2013][fov]") {
    CHECK(x87_fov_store_base(Code {0xF3, 0x0F, 0x11, 0x80, 0xA0, 0x00}) == std::nullopt);
}

TEST_CASE("x87 store to another field is rejected", "[tr2013][fov]") {
    CHECK(x87_fov_store_base(Code {0xD9, 0x98, 0xA4, 0x00, 0x00, 0x00}) == std::nullopt);
}

TEST_CASE("fst without pop is rejected", "[tr2013][fov]") {
    CHECK(x87_fov_store_base(Code {0xD9, 0x90, 0xA0, 0x00, 0x00, 0x00}) == std::nullopt);
}

// rm=4 means a SIB byte follows, so the bytes after ModRM are not the displacement.
TEST_CASE("x87 store through a SIB byte is rejected", "[tr2013][fov]") {
    CHECK(x87_fov_store_base(Code {0xD9, 0x9C, 0x24, 0xA0, 0x00, 0x00}) == std::nullopt);
}

TEST_CASE("x87 store with an 8-bit displacement is rejected", "[tr2013][fov]") {
    CHECK(x87_fov_store_base(Code {0xD9, 0x58, 0xA0, 0x8B, 0x4C, 0x24}) == std::nullopt);
}
