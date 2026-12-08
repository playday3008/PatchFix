#include <cstdint>

#include <array>
#include <limits>

#include <catch2/catch_test_macros.hpp>

#include "core/mem/x86/eflags.hpp"

using namespace mem::x86::eflags;

namespace {
    // IF, DF and the reserved bit 1, which a compare keeps.
    constexpr std::uintptr_t k_kept = 0x602;

    struct Cmp16Case {
        std::uint16_t  lhs;
        std::uint16_t  rhs;
        std::uintptr_t flags;
    };
} // namespace

TEST_CASE("comiss sets ZF, PF and CF and clears OF, SF and AF", "[mem][eflags]") {
    constexpr float k_nan = std::numeric_limits<float>::quiet_NaN();

    const auto flags = [](float a, float b) -> std::uintptr_t {
        return comiss(k_kept | k_status, a, b);
    };
    CHECK(flags(2.0F, 1.0F) == k_kept);
    CHECK(flags(1.0F, 2.0F) == (k_kept | k_cf));
    CHECK(flags(1.0F, 1.0F) == (k_kept | k_zf));
    CHECK(flags(0.0F, -0.0F) == (k_kept | k_zf));
    CHECK(flags(k_nan, 1.0F) == (k_kept | k_zf | k_pf | k_cf));
    CHECK(flags(1.0F, k_nan) == (k_kept | k_zf | k_pf | k_cf));
}

TEST_CASE("cmp16 sets the status flags like a 16-bit cmp", "[mem][eflags]") {
    // Expected values worked out from res = lhs - rhs (16 bit): CF borrow, PF even parity of the
    // low byte, AF borrow out of bit 3, ZF res == 0, SF bit 15, OF signed overflow.
    constexpr auto cases = std::to_array<Cmp16Case>({
        {.lhs = 0x05C4, .rhs = 0x05C4, .flags = k_zf | k_pf},               // equal
        {.lhs = 0x09CC, .rhs = 0x05C4, .flags = 0},                         // res 0x0408
        {.lhs = 0x05C4, .rhs = 0x09CC, .flags = k_cf | k_af | k_sf},        // res 0xFBF8
        {.lhs = 0x0000, .rhs = 0x0001, .flags = k_cf | k_pf | k_af | k_sf}, // res 0xFFFF
        {.lhs = 0x8000, .rhs = 0x0001, .flags = k_pf | k_af | k_of}, // res 0x7FFF, signed overflow
        {.lhs = 0x7FFF, .rhs = 0xFFFF, .flags = k_cf | k_pf | k_sf | k_of}, // res 0x8000
        {.lhs = 0x0010, .rhs = 0x0001, .flags = k_pf | k_af}, // res 0x000F, borrow out of bit 3
        {.lhs = 0x0003, .rhs = 0x0001, .flags = 0},           // res 0x0002, odd parity
    });

    for (const auto &c : cases) {
        INFO("lhs=" << c.lhs << " rhs=" << c.rhs);
        CHECK(cmp16(k_kept | k_status, c.lhs, c.rhs) == (k_kept | c.flags));
    }
}
