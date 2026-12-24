#include <cstddef>
#include <cstdint>

#include <array>
#include <limits>
#include <optional>

#include <catch2/catch_test_macros.hpp>

#include "core/patterns/encodes.hpp"

#include "games/game_data.hpp"

namespace {
    struct Fake {
        std::optional<std::uintptr_t> a;
        std::optional<std::uintptr_t> b;
    };

    constexpr auto entries = std::to_array<games::ScanEntry<Fake>>({
        {.name = "A", .field = &Fake::a, .offset = 0, .bytes = "11 22"},
        {.name = "B", .field = &Fake::b, .offset = 0, .bytes = "33 ? 44"},
    });
} // namespace

TEST_CASE("encodes matches a one byte value", "[encodes]") {
    STATIC_REQUIRE(patterns::encodes("44 38 76 22 74 ?", 3, 0x22, 1));
    STATIC_REQUIRE_FALSE(patterns::encodes("44 38 76 22 74 ?", 3, 0x23, 1));
}

TEST_CASE("encodes reads little-endian and checks the value fits", "[encodes]") {
    STATIC_REQUIRE(patterns::encodes("38 91 28 01 00 00 74", 2, 0x128, 4));
    STATIC_REQUIRE(patterns::encodes("38 91 28 01 00 00 74", 2, 0x128, 2));
    STATIC_REQUIRE_FALSE(patterns::encodes("38 91 28 01 00 00 74", 2, 0x128, 1));
}

TEST_CASE("encodes accepts lower case hex", "[encodes]") {
    STATIC_REQUIRE(patterns::encodes("8b 9a", 0, 0x9A8B, 2));
}

TEST_CASE("encodes rejects wildcards", "[encodes]") {
    STATIC_REQUIRE_FALSE(patterns::encodes("48 8B ? 01", 2, 0x0100, 2));
    STATIC_REQUIRE_FALSE(patterns::encodes("48 8B ?? 01", 2, 0x0100, 2));
}

TEST_CASE("encodes rejects out of range", "[encodes]") {
    STATIC_REQUIRE_FALSE(patterns::encodes("48 8B", 1, 0x8B, 2));
    STATIC_REQUIRE_FALSE(patterns::encodes("48 8B", 2, 0, 1));
    STATIC_REQUIRE_FALSE(patterns::encodes("48 8B", 0, 0x48, 0));
    STATIC_REQUIRE_FALSE(patterns::encodes("48 8B 00 00 00 00 00 00 00", 0, 0x48, 9));
}

TEST_CASE("encodes rejects an index whose end wraps around", "[encodes]") {
    constexpr auto max = std::numeric_limits<std::size_t>::max();
    STATIC_REQUIRE_FALSE(patterns::encodes("48 8B", max, 0, 1));
    STATIC_REQUIRE_FALSE(patterns::encodes("48 8B", max, 0, 2));
    STATIC_REQUIRE_FALSE(patterns::encodes("48 8B", max - 1, 0, 4));
}

TEST_CASE("encodes rejects malformed tokens", "[encodes]") {
    STATIC_REQUIRE_FALSE(patterns::encodes("4G 00", 0, 0, 1));
}

TEST_CASE("encodes: scan_bytes finds an entry by name", "[encodes]") {
    STATIC_REQUIRE(games::scan_bytes(entries, "B") == "33 ? 44");
    STATIC_REQUIRE(games::scan_bytes(entries, "A") == "11 22");
}
