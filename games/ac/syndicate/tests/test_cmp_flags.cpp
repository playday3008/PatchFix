#include <cstdint>

#include <array>

#include <catch2/catch_test_macros.hpp>

#include "games/ac/syndicate/cmp_flags.hpp"

using games::ac::syndicate::cmp16_flags;
using games::ac::syndicate::k_af;
using games::ac::syndicate::k_cf;
using games::ac::syndicate::k_of;
using games::ac::syndicate::k_pf;
using games::ac::syndicate::k_sf;
using games::ac::syndicate::k_zf;

namespace {
    struct Case {
        std::uint16_t lhs;
        std::uint16_t rhs;
        std::uint32_t flags;
    };
} // namespace

TEST_CASE("cmp16_flags matches the x86 CMP flags", "[syndicate][ds4]") {
    // Expected values worked out from res = lhs - rhs (16 bit): CF borrow, PF even parity of the
    // low byte, AF borrow out of bit 3, ZF res == 0, SF bit 15, OF signed overflow.
    constexpr auto cases = std::to_array<Case>({
        {.lhs = 0x05C4, .rhs = 0x05C4, .flags = k_zf | k_pf},        // equal
        {.lhs = 0x09CC, .rhs = 0x05C4, .flags = 0},                  // DS4 v2 vs v1: res 0x0408
        {.lhs = 0x05C4, .rhs = 0x09CC, .flags = k_cf | k_af | k_sf}, // res 0xFBF8
        {.lhs = 0x0000, .rhs = 0x0001, .flags = k_cf | k_pf | k_af | k_sf}, // res 0xFFFF
        {.lhs = 0x8000, .rhs = 0x0001, .flags = k_pf | k_af | k_of}, // res 0x7FFF, signed overflow
        {.lhs = 0x7FFF, .rhs = 0xFFFF, .flags = k_cf | k_pf | k_sf | k_of}, // res 0x8000
        {.lhs = 0x0010, .rhs = 0x0001, .flags = k_pf | k_af}, // res 0x000F, borrow out of bit 3
        {.lhs = 0x0003, .rhs = 0x0001, .flags = 0},           // res 0x0002, odd parity
    });

    for (const auto &c : cases) {
        INFO("lhs=" << c.lhs << " rhs=" << c.rhs);
        CHECK(cmp16_flags(c.lhs, c.rhs) == c.flags);
    }
}
