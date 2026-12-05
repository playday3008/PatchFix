#include <cstdint>

#include <array>

#include <catch2/catch_test_macros.hpp>

#include "core/mem/write.hpp"

TEST_CASE("mem::read reads values at an unaligned address", "[mem]") {
    alignas(8) const auto buf =
        std::to_array<std::uint8_t>({0xFF, 0x78, 0x56, 0x34, 0x12, 0xEF, 0xCD, 0xAB, 0x89});
    const auto addr = reinterpret_cast<std::uintptr_t>(buf.data()) + 1;

    CHECK(mem::read<std::uint32_t>(addr) == 0x1234'5678U);
    CHECK(mem::read<std::uint64_t>(addr) == 0x89AB'CDEF'1234'5678ULL);
    CHECK(mem::read<std::array<std::uint8_t, 2>>(addr) ==
          std::to_array<std::uint8_t>({0x78, 0x56}));
}
