#include <cstdint>

#include <array>
#include <optional>
#include <string>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

#include "core/hooks/registry/config_base.hpp"
#include "core/hooks/registry/dep_list.hpp"
#include "core/hooks/registry/hook_traits.hpp"
#include "core/hooks/registry/registry.hpp"
#include "core/hooks/registry/validate.hpp"

#include "games/game_data.hpp"

// A miniature stand-in for a real game_data: two scanned patterns, one of which
// a hook treats as optional.
namespace {
    struct MockAddrs {
        std::optional<std::uintptr_t> required_addr;
        std::optional<std::uintptr_t> optional_addr;
        std::optional<std::uintptr_t> unscanned_addr;
        std::optional<std::uintptr_t> alt_addr;
    };

    using MockField = std::optional<std::uintptr_t> MockAddrs::*;

    struct MockData {
        using ResolvedAddresses = MockAddrs;

        // clang-format off
        static constexpr auto scan_entries = std::to_array<games::ScanEntry<MockAddrs>>({
            {.name = "REQUIRED_SIG", .field = &MockAddrs::required_addr, .offset = 0, .bytes = "90"},
            {.name = "OPTIONAL_SIG", .field = &MockAddrs::optional_addr, .offset = 0, .bytes = "91"},
            {.name = "ALT_SIG",      .field = &MockAddrs::alt_addr,      .offset = 0, .bytes = "92"},
            {.name = "ALT_SIG_GOG",  .field = &MockAddrs::alt_addr,      .offset = 0, .bytes = "93"},
        });
        // clang-format on
    };

    struct MockHook {};
} // namespace

namespace hooks {
    template<>
    struct HookTraits<MockHook> {
        [[maybe_unused]]
        static constexpr std::string_view name = "MockHook";

        using Addrs     = MockAddrs;
        using Config    = empty_config;
        using hard_deps = dep_list<>;
        using soft_deps = dep_list<>;

        static constexpr auto required_patterns = std::to_array<MockField>({
            &MockAddrs::required_addr,
        });
        static constexpr auto optional_patterns = std::to_array<MockField>({
            &MockAddrs::optional_addr,
        });

        [[maybe_unused]] static auto install(const Addrs & /*addrs*/) -> bool { return true; }
    };
} // namespace hooks

namespace {
    auto pattern_name(MockField field) -> std::string {
        using Ops = hooks::detail::RegistryOps<hooks::hook_list<MockHook>>;
        return Ops::pattern_name<MockData>(field);
    }
} // namespace

TEST_CASE("pattern_name resolves a member pointer to its signature name", "[registry][patterns]") {
    CHECK(pattern_name(&MockAddrs::required_addr) == "REQUIRED_SIG");
    CHECK(pattern_name(&MockAddrs::optional_addr) == "OPTIONAL_SIG");
}

// A trait may name a field the game never scans for. Reporting that as a missing
// optional is still useful, so the lookup degrades instead of reading past the end.
TEST_CASE("pattern_name falls back when the field has no scan entry", "[registry][patterns]") {
    CHECK(pattern_name(&MockAddrs::unscanned_addr) == "<unscanned>");
}

// Alternatives for different builds share a field; a report names them all so
// the log line can be matched against whichever one the build should have hit.
TEST_CASE("pattern_name joins the names of alternative signatures", "[registry][patterns]") {
    CHECK(pattern_name(&MockAddrs::alt_addr) == "ALT_SIG|ALT_SIG_GOG");
}

TEST_CASE("required and optional patterns are disjoint", "[registry][patterns]") {
    STATIC_CHECK(hooks::detail::patterns_are_disjoint<MockHook>());
}
