#include <cstddef>
#include <cstdint>

#include <array>
#include <expected>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "games/game_data.hpp"
#include "games/scan.hpp"

namespace {
    struct Addrs {
        std::optional<std::uintptr_t> a;
        std::optional<std::uintptr_t> b;
    };

    using Entry = games::ScanEntry<Addrs>;

    // Stands in for patterns::find_unique: a pattern "matches" when it is a key of
    // `hits`, and each call is counted by signature name.
    struct FakeMatcher {
        std::map<std::string_view, std::uintptr_t> hits;
        std::map<std::string, int>                 calls;

        auto operator()(std::string_view name, std::string_view bytes, std::ptrdiff_t offset)
            -> std::expected<std::uintptr_t, std::string> {
            ++calls[std::string(name)];
            if (auto it = hits.find(bytes); it != hits.end()) {
                return it->second + static_cast<std::uintptr_t>(offset);
            }
            return std::unexpected(std::string(name) + " not found");
        }
    };

    auto resolve(std::span<const Entry> entries, FakeMatcher &matcher)
        -> games::ScanOutcome<Addrs> {
        return games::resolve_scan_entries<Addrs>(entries, std::ref(matcher));
    }
} // namespace

TEST_CASE("a single entry resolves its field", "[scan]") {
    constexpr auto entries = std::to_array<Entry>({
        {.name = "A", .field = &Addrs::a, .offset = 0, .bytes = "11"},
    });
    FakeMatcher    matcher {.hits = {{"11", 0x1000}}, .calls = {}};

    const auto out = resolve(entries, matcher);

    CHECK(out.addrs.a == 0x1000);
    CHECK(out.missing.empty());
    CHECK(out.superseded.empty());
    REQUIRE(out.resolved.size() == 1);
    CHECK(out.resolved[0].first == "A");
    CHECK(out.resolved[0].second == 0x1000);
}

TEST_CASE("the entry's offset is passed to the matcher", "[scan]") {
    constexpr auto entries = std::to_array<Entry>({
        {.name = "A", .field = &Addrs::a, .offset = 0x0A, .bytes = "11"},
    });
    FakeMatcher    matcher {.hits = {{"11", 0x1000}}, .calls = {}};

    CHECK(resolve(entries, matcher).addrs.a == 0x100A);
}

TEST_CASE("first resolving alternative wins and later ones are not scanned", "[scan]") {
    constexpr auto entries = std::to_array<Entry>({
        {.name = "A", .field = &Addrs::a, .offset = 0, .bytes = "11"},
        {.name = "A_GOG", .field = &Addrs::a, .offset = 0, .bytes = "22"},
    });
    FakeMatcher    matcher {.hits = {{"11", 0x1000}, {"22", 0x2000}}, .calls = {}};

    const auto out = resolve(entries, matcher);

    CHECK(out.addrs.a == 0x1000);
    CHECK(matcher.calls["A_GOG"] == 0);
    CHECK(out.missing.empty());
    CHECK(out.superseded.empty());
}

TEST_CASE("a later alternative resolves when the first misses", "[scan]") {
    constexpr auto entries = std::to_array<Entry>({
        {.name = "A", .field = &Addrs::a, .offset = 0, .bytes = "11"},
        {.name = "A_GOG", .field = &Addrs::a, .offset = 0, .bytes = "22"},
    });
    FakeMatcher    matcher {.hits = {{"22", 0x2000}}, .calls = {}};

    const auto out = resolve(entries, matcher);

    CHECK(out.addrs.a == 0x2000);
    CHECK(out.missing.empty());
    CHECK(out.superseded == std::vector<std::string> {"A not found"});
}

TEST_CASE("a field no alternative resolves reports every error", "[scan]") {
    constexpr auto entries = std::to_array<Entry>({
        {.name = "A", .field = &Addrs::a, .offset = 0, .bytes = "11"},
        {.name = "A_GOG", .field = &Addrs::a, .offset = 0, .bytes = "22"},
    });
    FakeMatcher    matcher;

    const auto out = resolve(entries, matcher);

    CHECK_FALSE(out.addrs.a.has_value());
    CHECK(out.missing == std::vector<std::string> {"A not found", "A_GOG not found"});
    CHECK(out.superseded.empty());
}

TEST_CASE("fields resolve independently", "[scan]") {
    constexpr auto entries = std::to_array<Entry>({
        {.name = "A", .field = &Addrs::a, .offset = 0, .bytes = "11"},
        {.name = "B", .field = &Addrs::b, .offset = 0, .bytes = "33"},
    });
    FakeMatcher    matcher {.hits = {{"11", 0x1000}}, .calls = {}};

    const auto out = resolve(entries, matcher);

    CHECK(out.addrs.a == 0x1000);
    CHECK_FALSE(out.addrs.b.has_value());
    CHECK(out.missing == std::vector<std::string> {"B not found"});
}

TEST_CASE("distinct fields count alternatives for one field once", "[scan]") {
    constexpr auto entries = std::to_array<Entry>({
        {.name = "A", .field = &Addrs::a, .offset = 0, .bytes = "11"},
        {.name = "B", .field = &Addrs::b, .offset = 0, .bytes = "33"},
        {.name = "A_GOG", .field = &Addrs::a, .offset = 0, .bytes = "22"},
    });

    STATIC_REQUIRE(games::distinct_scan_fields<Addrs>(entries) == 2);
}

TEST_CASE("distinct fields of no entries is zero", "[scan]") {
    STATIC_REQUIRE(games::distinct_scan_fields<Addrs>(std::span<const Entry> {}) == 0);
}
