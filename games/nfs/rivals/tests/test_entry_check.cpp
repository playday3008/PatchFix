#include <cstdint>

#include <array>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

#include "core/mem/address.hpp"

#include "games/nfs/rivals/entry_check.hpp"

using games::nfs::rivals::entry_matches;

namespace {
    using namespace std::string_view_literals;

    constexpr std::array<std::uint8_t, 8> k_code = {0x48, 0x89, 0x5C, 0x24, 0x10, 0x57, 0x48, 0x83};

    auto addr_of(const std::array<std::uint8_t, 8> &code) -> std::uintptr_t {
        return mem::address_of(code.data());
    }
} // namespace

TEST_CASE("entry_matches compares the bytes at an address", "[nfs-rivals][entry]") {
    SECTION("equal bytes match") {
        CHECK(entry_matches(addr_of(k_code), "\x48\x89\x5C\x24\x10\x57\x48\x83"sv));
    }
    SECTION("a prefix matches") {
        CHECK(entry_matches(addr_of(k_code), "\x48\x89\x5C"sv));
    }
    SECTION("one different byte fails") {
        CHECK_FALSE(entry_matches(addr_of(k_code), "\x48\x89\x5C\x24\x10\x57\x48\x84"sv));
    }
    SECTION("a different first byte fails") {
        CHECK_FALSE(entry_matches(addr_of(k_code), "\x49\x89"sv));
    }
    SECTION("an empty expectation matches nothing") {
        CHECK_FALSE(entry_matches(addr_of(k_code), ""sv));
    }
    SECTION("a null address fails without a read") {
        CHECK_FALSE(entry_matches(0, "\x48"sv));
    }
}
