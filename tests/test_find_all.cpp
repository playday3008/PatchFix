#include <cstddef>
#include <cstdint>

#include <algorithm>

#include <catch2/catch_test_macros.hpp>

#include "core/patterns/signatures.hpp"
#include "core/win32/pe.hpp"

// The test executable's own code stands in for a game's: `ret` occurs in it many times over.

TEST_CASE("find_all returns every match in address order inside .text", "[patterns]") {
    const auto text = win32::pe::find_section(nullptr, ".text");
    REQUIRE(text.has_value());
    const auto found = patterns::find_all("C3", 0);
    REQUIRE(found.size() > 1);
    CHECK(std::ranges::is_sorted(found));
    CHECK(std::ranges::all_of(found, [&](std::uintptr_t addr) -> bool {
        return addr >= text->base && addr < text->end();
    }));
}

TEST_CASE("find_all adds the offset to every match", "[patterns]") {
    const auto at      = patterns::find_all("C3", 0);
    const auto shifted = patterns::find_all("C3", 1);
    REQUIRE(at.size() == shifted.size());
    for (std::size_t i = 0; i < at.size(); ++i) {
        CHECK(shifted[i] == at[i] + 1);
    }
}

TEST_CASE("find_all finds nothing for bytes that do not occur", "[patterns]") {
    CHECK(patterns::find_all("0F 0B 0F 0B 0F 0B 0F 0B 0F 0B 0F 0B 0F 0B 0F 0B CC CC 0F 0B", 0)
              .empty());
}
