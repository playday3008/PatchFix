#include <cstddef>
#include <cstdint>

#include <array>
#include <filesystem>
#include <fstream>
#include <regex>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "core/diagnostics/crash_journal.hpp"
#include "core/diagnostics/patch_registry.hpp"

#include "temp_dir.hpp"

namespace patch_registry = diagnostics::patch_registry;
namespace crash_journal  = diagnostics::crash_journal;

namespace {
    // Fake addresses, one region per test: the registry only records them, it never reads them,
    // and it is shared by the whole process.
    constexpr std::uintptr_t k_nearest_base   = 0x6F00'0000;
    constexpr std::uintptr_t k_threshold_base = 0x6E00'0000;
    constexpr std::uintptr_t k_edges_base     = 0x6D00'0000;
    constexpr std::uintptr_t k_first_base     = 0x6C00'0000;

    void add(std::uintptr_t base, std::size_t size, std::string_view name) {
        patch_registry::add(base, size, {}, name, patch_registry::Type::byte_write);
    }

    void write_journal(const std::filesystem::path &path, std::string_view content) {
        std::ofstream(path, std::ios::binary) << content;
    }

    // Opens the journal at `path` as the next session would and returns what it reads.
    auto previous_session(const std::filesystem::path &path) -> crash_journal::State {
        crash_journal::open(path);
        auto state = crash_journal::read_previous();
        crash_journal::close();
        return state;
    }

    // A journal of exactly `size` bytes for an unclean session that installed `Hook`.
    auto unclean_journal_of_size(std::size_t size) -> std::string {
        std::string journal = "session_start 2026-01-01T00:00:00\nhook_installed Hook\n";
        constexpr std::string_view filler_prefix = "init_complete ";
        journal += filler_prefix;
        journal.append(size - journal.size() - 1, 'x');
        journal += '\n';
        return journal;
    }
} // namespace

TEST_CASE("attribute prefers a containing patch, then the nearest one", "[patch_registry]") {
    constexpr std::uintptr_t base = k_nearest_base;
    add(base, 8, "Contained");
    add(base + 0x100, 8, "Later");

    const auto inside = patch_registry::attribute(base + 4);
    CHECK(inside.match == patch_registry::Match::contains);
    CHECK(std::string {inside.entry.hook_name} == "Contained");
    CHECK(inside.distance == 0);

    const auto after = patch_registry::attribute(base + 0x10);
    CHECK(after.match == patch_registry::Match::nearby);
    CHECK(std::string {after.entry.hook_name} == "Contained");
    CHECK(after.distance == 8);

    const auto before = patch_registry::attribute(base + 0xF0);
    CHECK(before.match == patch_registry::Match::nearby);
    CHECK(std::string {before.entry.hook_name} == "Later");
    CHECK(before.distance == 0x10);

    CHECK(patch_registry::attribute(base + 0x80, 16).match == patch_registry::Match::none);

    // 0x7C past the end of the first patch and 0x7C before the start of the second.
    const auto tie = patch_registry::attribute(base + 0x84, 0x7C);
    CHECK(tie.match == patch_registry::Match::nearby);
    CHECK(std::string {tie.entry.hook_name} == "Contained");
    CHECK(tie.distance == 0x7C);
}

TEST_CASE("attribute counts a gap equal to the threshold as near on both sides",
          "[patch_registry]") {
    constexpr std::uintptr_t base = k_threshold_base;
    add(base, 4, "Before");
    add(base + 0x1000, 4, "After");

    const auto past_before = patch_registry::attribute(base + 4 + 32, 32);
    CHECK(past_before.match == patch_registry::Match::nearby);
    CHECK(std::string {past_before.entry.hook_name} == "Before");
    CHECK(past_before.distance == 32);
    CHECK(patch_registry::attribute(base + 4 + 33, 32).match == patch_registry::Match::none);

    const auto short_of_after = patch_registry::attribute(base + 0x1000 - 32, 32);
    CHECK(short_of_after.match == patch_registry::Match::nearby);
    CHECK(std::string {short_of_after.entry.hook_name} == "After");
    CHECK(short_of_after.distance == 32);
    CHECK(patch_registry::attribute(base + 0x1000 - 33, 32).match == patch_registry::Match::none);
}

TEST_CASE("A patch contains its first byte but not the byte past its end", "[patch_registry]") {
    constexpr std::uintptr_t base = k_edges_base;
    add(base, 4, "Edges");

    CHECK(patch_registry::attribute(base).match == patch_registry::Match::contains);
    CHECK(patch_registry::attribute(base + 3).match == patch_registry::Match::contains);

    const auto past_end = patch_registry::attribute(base + 4);
    CHECK(past_end.match == patch_registry::Match::nearby);
    CHECK(past_end.distance == 0);

    const auto before_start = patch_registry::attribute(base - 1);
    CHECK(before_start.match == patch_registry::Match::nearby);
    CHECK(before_start.distance == 1);
}

TEST_CASE("add keeps the first record for an address and at most 64 original bytes",
          "[patch_registry]") {
    constexpr std::uintptr_t  base = k_first_base;
    std::vector<std::uint8_t> first(100, 0xAA);
    first.back()       = 0xCC;
    const auto rewrite = std::to_array<std::uint8_t>({0xBB, 0xBB});
    patch_registry::add(base, first.size(), first, "First", patch_registry::Type::mid_hook);
    patch_registry::add(base, rewrite.size(), rewrite, "Second", patch_registry::Type::byte_write);

    const auto found = patch_registry::attribute(base + 50);
    REQUIRE(found.match == patch_registry::Match::contains);
    CHECK(std::string {found.entry.hook_name} == "First");
    CHECK(found.entry.size == 100);
    CHECK(found.entry.type == patch_registry::Type::mid_hook);
    CHECK(found.entry.original_size == 64);
    CHECK(found.entry.original_bytes.at(0) == 0xAA);
    CHECK(found.entry.original_bytes.at(63) == 0xAA);
}

TEST_CASE("A session that never wrote its clean marker reads back unclean with its hooks",
          "[crash_journal]") {
    const test::TempDir dir(L"PatchFix journal");
    const auto          path = dir.path() / L"journal.txt";

    crash_journal::open(path);
    crash_journal::write_session_start();
    crash_journal::write_hook_installed("First");
    crash_journal::write_hook_installed("Second");
    crash_journal::write_init_complete();
    crash_journal::close();

    const auto state = previous_session(path);
    CHECK_FALSE(state.clean);
    CHECK(state.hooks_active == std::vector<std::string> {"First", "Second"});
    CHECK(std::regex_match(state.timestamp, std::regex(R"(\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2})")));
}

TEST_CASE("A session that wrote its clean marker reads back clean", "[crash_journal]") {
    const test::TempDir dir(L"PatchFix journal");
    const auto          path = dir.path() / L"journal.txt";

    crash_journal::open(path);
    crash_journal::write_session_start();
    crash_journal::write_hook_installed("First");
    crash_journal::write_session_clean();
    crash_journal::close();

    const auto state = previous_session(path);
    CHECK(state.clean);
    CHECK(state.hooks_active == std::vector<std::string> {"First"});
}

TEST_CASE("A session start partway through the journal discards the session before it",
          "[crash_journal]") {
    const test::TempDir dir(L"PatchFix journal");
    const auto          path = dir.path() / L"journal.txt";
    write_journal(path,
                  "session_start 2026-01-01T00:00:00\n"
                  "hook_installed Old\n"
                  "session_clean 2026-01-01T01:00:00\n"
                  "session_start 2026-01-02T00:00:00\n"
                  "hook_installed New\n");

    const auto state = previous_session(path);
    CHECK_FALSE(state.clean);
    CHECK(state.hooks_active == std::vector<std::string> {"New"});
    CHECK(state.timestamp == "2026-01-02T00:00:00");
}

TEST_CASE("An empty or over-4-KiB journal reads as clean", "[crash_journal]") {
    const test::TempDir dir(L"PatchFix journal");
    const auto          path = dir.path() / L"journal.txt";

    write_journal(path, "");
    CHECK(previous_session(path).clean);

    write_journal(path, unclean_journal_of_size(4096));
    const auto at_limit = previous_session(path);
    CHECK_FALSE(at_limit.clean);
    CHECK(at_limit.hooks_active == std::vector<std::string> {"Hook"});

    write_journal(path, unclean_journal_of_size(4097));
    const auto over_limit = previous_session(path);
    CHECK(over_limit.clean);
    CHECK(over_limit.hooks_active.empty());
}
