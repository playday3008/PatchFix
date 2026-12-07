#include <cmath>
#include <cstdint>

#include <limits>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "core/mem/hook.hpp"

#include "games/ac/rogue/replay.hpp"
#include "games/ac/rogue/structs.hpp"

namespace replay = games::ac::rogue::replay;

namespace {
    constexpr float k_nan = std::numeric_limits<float>::quiet_NaN();

    // IF, DF and the reserved bit 1, which comiss keeps, plus OF, SF and AF, which it clears.
    constexpr std::uintptr_t k_kept    = 0x602;
    constexpr std::uintptr_t k_cleared = replay::k_of | replay::k_sf | replay::k_af;

    constexpr std::uint64_t k_rsi = 0xAAAABBBBCCCCDDDDULL;
    constexpr std::uint64_t k_rdx = 0x1111222233334444ULL;

    auto display_flag(float xmm1, float xmm0) -> mem::Registers {
        mem::Registers regs {};
        regs.rflags      = k_kept | k_cleared | replay::k_cf | replay::k_zf | replay::k_pf;
        regs.rsi         = k_rsi;
        regs.rdx         = k_rdx;
        regs.xmm1.f32[0] = xmm1;
        regs.xmm0.f32[0] = xmm0;
        replay::display_flag(regs);
        return regs;
    }
} // namespace

TEST_CASE("comiss_flags sets ZF, PF and CF like comiss", "[rogue][replay]") {
    const auto flags = [](float a, float b) -> std::uintptr_t {
        return replay::comiss_flags(k_kept | k_cleared, a, b);
    };
    CHECK(flags(2.0F, 1.0F) == k_kept);
    CHECK(flags(1.0F, 2.0F) == (k_kept | replay::k_cf));
    CHECK(flags(1.0F, 1.0F) == (k_kept | replay::k_zf));
    CHECK(flags(0.0F, -0.0F) == (k_kept | replay::k_zf));
    CHECK(flags(k_nan, 1.0F) == (k_kept | replay::k_zf | replay::k_pf | replay::k_cf));
    CHECK(flags(1.0F, k_nan) == (k_kept | replay::k_zf | replay::k_pf | replay::k_cf));
}

TEST_CASE("display_flag runs mov edx, esi unless xmm1 >= xmm0", "[rogue][replay]") {
    SECTION("below") {
        const auto regs = display_flag(1.0F, 4.0F);
        CHECK(regs.rflags == (k_kept | replay::k_cf));
        CHECK(regs.rdx == 0xCCCCDDDDULL);
    }
    SECTION("equal") {
        const auto regs = display_flag(4.0F, 4.0F);
        CHECK(regs.rflags == (k_kept | replay::k_zf));
        CHECK(regs.rdx == k_rdx);
    }
    SECTION("above") {
        const auto regs = display_flag(5.0F, 4.0F);
        CHECK(regs.rflags == k_kept);
        CHECK(regs.rdx == k_rdx);
    }
    SECTION("NaN") {
        const auto regs = display_flag(k_nan, 4.0F);
        CHECK(regs.rflags == (k_kept | replay::k_zf | replay::k_pf | replay::k_cf));
        CHECK(regs.rdx == 0xCCCCDDDDULL);
    }
}

TEST_CASE("coord_transform takes the ja path only when xmm1 > xmm0 * 9/16", "[rogue][replay]") {
    games::ac::rogue::Vec2f a5 {.x = 2.0F, .y = 3.0F};
    mem::Registers          regs {};
    regs.r10         = reinterpret_cast<std::uintptr_t>(&a5);
    regs.xmm3.f32[0] = 1.0F;
    regs.xmm0.f32[1] = 7.0F;

    SECTION("taller than 16:9 rescales y") {
        regs.xmm0.f32[0] = 1920.0F;
        regs.xmm1.f32[0] = 1200.0F;
        replay::coord_transform(regs);
        CHECK(regs.xmm2.f32[0] == 1080.0F);
        CHECK(regs.xmm2.f32[1] == 7.0F);
        CHECK(a5.y == Catch::Approx(1200.0 / 1080.0));
        CHECK(a5.x == 2.0F);
        CHECK(regs.xmm0.f32[0] == 1920.0F);
        CHECK(regs.xmm1.f32[0] == 1200.0F);
    }
    SECTION("wider than 16:9 rescales x") {
        regs.xmm0.f32[0] = 2560.0F;
        regs.xmm1.f32[0] = 1080.0F;
        replay::coord_transform(regs);
        CHECK(regs.xmm1.f32[0] == Catch::Approx(1920.0));
        CHECK(a5.x == Catch::Approx(2.0 * 2560.0 / 1920.0));
        CHECK(regs.xmm0.f32[0] == a5.x);
        CHECK(a5.y == 3.0F);
    }
    SECTION("exactly 16:9 is not ja and keeps x") {
        regs.xmm0.f32[0] = 1920.0F;
        regs.xmm1.f32[0] = 1080.0F;
        replay::coord_transform(regs);
        CHECK(a5.x == Catch::Approx(2.0));
        CHECK(a5.y == 3.0F);
    }
    SECTION("NaN is not ja") {
        regs.xmm0.f32[0] = 1920.0F;
        regs.xmm1.f32[0] = k_nan;
        replay::coord_transform(regs);
        CHECK(std::isnan(a5.x));
        CHECK(a5.y == 3.0F);
        CHECK((regs.rflags & replay::k_pf) != 0);
    }
}
