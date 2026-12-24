#include <cstdint>

#include <array>
#include <limits>
#include <optional>

#include <catch2/catch_test_macros.hpp>

#include "games/nfs/rivals/hooks/sim_rate.hpp"

using games::nfs::rivals::PatchGate;
using games::nfs::rivals::rel32_to;
using games::nfs::rivals::sse_rip_disp;
using games::nfs::rivals::tick_length_slot_after;

TEST_CASE("sse_rip_disp finds the displacement of RIP-relative movss and mulss",
          "[nfs-rivals][sim-rate]") {
    // movss xmm7, [rip+d]; movss xmm9, [rip+d] (REX.R); mulss xmm3, [rip+d]
    CHECK(sse_rip_disp(std::to_array<std::uint8_t>({0xF3, 0x0F, 0x10, 0x3D, 1, 2, 3, 4})) == 4);
    CHECK(sse_rip_disp(std::to_array<std::uint8_t>({0xF3, 0x44, 0x0F, 0x10, 0x0D, 1, 2, 3, 4})) ==
          5);
    CHECK(sse_rip_disp(std::to_array<std::uint8_t>({0xF3, 0x0F, 0x59, 0x1D, 1, 2, 3, 4})) == 4);
}

TEST_CASE("sse_rip_disp rejects anything else", "[nfs-rivals][sim-rate]") {
    // movss xmm0, [rax]: no displacement from RIP.
    CHECK_FALSE(
        sse_rip_disp(std::to_array<std::uint8_t>({0xF3, 0x0F, 0x10, 0x00, 0, 0, 0, 0})).has_value());
    // movsd, not movss.
    CHECK_FALSE(
        sse_rip_disp(std::to_array<std::uint8_t>({0xF2, 0x0F, 0x10, 0x05, 0, 0, 0, 0})).has_value());
    // Too short to hold the displacement.
    CHECK_FALSE(sse_rip_disp(std::to_array<std::uint8_t>({0xF3, 0x0F, 0x10, 0x05, 0})).has_value());
}

TEST_CASE("rel32_to reaches targets within 2 GB either way", "[nfs-rivals][sim-rate]") {
    CHECK(rel32_to(0x140001000, 0x141DF9CB0) == 0x141DF9CB0 - 0x140001000);
    CHECK(rel32_to(0x141DF9CB0, 0x140001000) == -(0x141DF9CB0 - 0x140001000));
    constexpr std::uintptr_t base = 0x140000000;
    CHECK_FALSE(rel32_to(base, base + (std::uintptr_t {1} << 31U)).has_value());
    CHECK(rel32_to(0x180000000, 0x100000000) == std::numeric_limits<std::int32_t>::min());
}

TEST_CASE("tick_length_slot_after rounds up to 16 within the page", "[nfs-rivals][sim-rate]") {
    CHECK(tick_length_slot_after(0x141DF9C9F) == 0x141DF9CA0);
    CHECK(tick_length_slot_after(0x141DF9CA0) == 0x141DF9CA0);
    CHECK(tick_length_slot_after(0x141DF9FFC) == std::nullopt); // slot 0x...A000 is the next page
    CHECK(tick_length_slot_after(0x141DF9FF0) == 0x141DF9FF0);  // last aligned slot in the page
    CHECK(tick_length_slot_after(0x141DF9FF1) == std::nullopt); // rounds up past the page
    CHECK(tick_length_slot_after(0x141DFA000) == std::nullopt); // ends on a page boundary
}

TEST_CASE("PatchGate patches at the apply when planning came first", "[nfs-rivals][sim-rate]") {
    PatchGate gate;
    gate.planned();
    CHECK(gate.applied(60) == 60U);
    CHECK(gate.frame() == std::nullopt);
    CHECK(gate.applied(60) == std::nullopt);
}

TEST_CASE("PatchGate patches on the next frame when the apply came first",
          "[nfs-rivals][sim-rate]") {
    PatchGate gate;
    CHECK(gate.applied(60) == std::nullopt);
    CHECK(gate.frame() == std::nullopt);
    gate.planned();
    CHECK(gate.frame() == 60U);
    CHECK(gate.frame() == std::nullopt);
}

TEST_CASE("PatchGate keeps the first rate", "[nfs-rivals][sim-rate]") {
    PatchGate gate;
    CHECK(gate.applied(30) == std::nullopt);
    CHECK(gate.applied(60) == std::nullopt);
    gate.planned();
    CHECK(gate.frame() == 30U);
}

TEST_CASE("PatchGate hands out nothing before any apply", "[nfs-rivals][sim-rate]") {
    PatchGate gate;
    gate.planned();
    CHECK(gate.frame() == std::nullopt);
}
