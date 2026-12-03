#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <Windows.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <mini/ini.h>

#include "core/logger.hpp"

#include "core/hooks/registry/config_base.hpp"
#include "core/hooks/registry/dep_list.hpp"
#include "core/hooks/registry/hook_traits.hpp"
#include "core/hooks/registry/registry.hpp"

#include "games/game_data.hpp"

#include "temp_dir.hpp"

using Catch::Matchers::ContainsSubstring;

namespace {
    struct MockAddrs {
        std::optional<std::uintptr_t> root;
        std::optional<std::uintptr_t> child;
        std::optional<std::uintptr_t> extra;
        std::optional<std::uintptr_t> unscanned;
    };

    using MockField = std::optional<std::uintptr_t> MockAddrs::*;

    // `unscanned` has no scan entry, so the registry cannot name it.
    struct MockGame {
        using ResolvedAddresses = MockAddrs;

        static constexpr auto scan_entries = std::to_array<games::ScanEntry<MockAddrs>>({
            {.name = "RootSig", .field = &MockAddrs::root, .offset = 0, .bytes = "90"},
            {.name = "ChildSig", .field = &MockAddrs::child, .offset = 0, .bytes = "90"},
            {.name = "ExtraSig", .field = &MockAddrs::extra, .offset = 0, .bytes = "90"},
        });
    };

    auto all_found() -> MockAddrs {
        return {.root = 1, .child = 2, .extra = 3, .unscanned = 4};
    }

    enum class Id : std::uint8_t { Root, Child, Soft, Optional, Count };

    enum class Outcome : std::uint8_t { Succeed, Fail, Fault };

    std::array<Outcome, std::to_underlying(Id::Count)> g_outcome {};

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
    // Hooks whose install ran, in call order.
    std::vector<Id> g_calls;
#pragma clang diagnostic pop

    void reset_mocks() {
        g_outcome.fill(Outcome::Succeed);
        g_calls.clear();
    }

    template<Id I, typename HardDeps = hooks::dep_list<>, typename SoftDeps = hooks::dep_list<>>
    struct MockTraits {
        using Addrs     = MockAddrs;
        using Config    = hooks::empty_config;
        using hard_deps = HardDeps;
        using soft_deps = SoftDeps;

        static constexpr auto required_patterns = std::array<MockField, 0> {};
        static constexpr auto optional_patterns = std::array<MockField, 0> {};

        static auto install(const Addrs & /*addrs*/) -> bool {
            g_calls.push_back(I);
            switch (g_outcome.at(std::to_underlying(I))) {
                case Outcome::Succeed:
                    return true;
                case Outcome::Fail:
                    return false;
                case Outcome::Fault:
                default:
                    RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
                    return true;
            }
        }
    };

    struct RootHook {};
    struct ChildHook {};
    struct SoftHook {};
    struct OptionalHook {};
} // namespace

namespace hooks {
    template<>
    struct HookTraits<RootHook> : MockTraits<Id::Root> {
        static constexpr std::string_view name              = "Root";
        static constexpr auto             required_patterns = std::to_array<MockField>({
            &MockAddrs::root,
        });
    };

    template<>
    struct HookTraits<ChildHook> : MockTraits<Id::Child, dep_list<RootHook>> {
        static constexpr std::string_view name              = "Child";
        static constexpr auto             required_patterns = std::to_array<MockField>({
            &MockAddrs::child,
        });
    };

    template<>
    struct HookTraits<SoftHook> : MockTraits<Id::Soft, dep_list<>, dep_list<RootHook>> {
        static constexpr std::string_view name = "Soft";
    };

    template<>
    struct HookTraits<OptionalHook> : MockTraits<Id::Optional> {
        static constexpr std::string_view name              = "Optional";
        static constexpr auto             optional_patterns = std::to_array<MockField>({
            &MockAddrs::extra,
            &MockAddrs::unscanned,
        });
    };
} // namespace hooks

namespace {
    // Dependents come before Root, so only the topological sort puts Root first.
    using MockRegistry =
        hooks::Registry<hooks::hook_list<ChildHook, SoftHook, OptionalHook, RootHook>>;

    // Sends the log to a file in a temp directory for the duration of one test. `logger` is a
    // process-wide singleton, so this assumes no other code in the process has initialized it.
    class LogCapture {
      public:
        LogCapture() { logger::init(m_file); }
        LogCapture(const LogCapture &)                     = delete;
        LogCapture(LogCapture &&)                          = delete;
        auto operator=(const LogCapture &) -> LogCapture & = delete;
        auto operator=(LogCapture &&) -> LogCapture &      = delete;
        ~LogCapture() { logger::shutdown(); }

        // Shuts the logger down, so every line is flushed and the file closed, and returns what
        // it wrote.
        auto finish() -> std::string {
            logger::shutdown();
            std::ifstream in(m_file);
            return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        }

      private:
        test::TempDir         m_dir {L"PatchFix registry"};
        std::filesystem::path m_file = m_dir.path() / L"registry.log";
    };

    auto position(Id id) -> std::ptrdiff_t {
        return std::ranges::distance(g_calls.begin(), std::ranges::find(g_calls, id));
    }

    auto called(Id id) -> bool {
        return std::ranges::contains(g_calls, id);
    }
} // namespace

TEST_CASE("install_all installs every hook when all patterns resolve", "[registry][install]") {
    reset_mocks();
    LogCapture         log;
    MockRegistry       registry;
    mINI::INIStructure ini;

    registry.install_all<MockGame>(all_found(), ini);

    CHECK(registry.installed<RootHook>());
    CHECK(registry.installed<ChildHook>());
    CHECK(registry.installed<SoftHook>());
    CHECK(registry.installed<OptionalHook>());
    CHECK(registry.enabled<ChildHook>());
    CHECK(g_calls.size() == 4);
    CHECK_THAT(log.finish(),
               ContainsSubstring("Initialization complete: 4/4 enabled hooks installed (4 total)"));
}

TEST_CASE("install_all installs dependencies before their dependents", "[registry][install]") {
    reset_mocks();
    MockRegistry       registry;
    mINI::INIStructure ini;

    registry.install_all<MockGame>(all_found(), ini);

    REQUIRE(g_calls.size() == 4);
    CHECK(position(Id::Root) < position(Id::Child));
    CHECK(position(Id::Root) < position(Id::Soft));
}

TEST_CASE("install_all skips a hook whose required pattern is missing", "[registry][install]") {
    reset_mocks();
    LogCapture         log;
    MockRegistry       registry;
    mINI::INIStructure ini;
    auto               addrs = all_found();
    addrs.child.reset();

    registry.install_all<MockGame>(addrs, ini);

    CHECK_FALSE(called(Id::Child));
    CHECK_FALSE(registry.installed<ChildHook>());
    CHECK_FALSE(registry.enabled<ChildHook>());
    CHECK(registry.installed<RootHook>());
    const auto text = log.finish();
    CHECK_THAT(text, ContainsSubstring("Hook 'Child': missing required patterns, skipping"));
    CHECK_THAT(text,
               ContainsSubstring("Initialization complete: 3/4 enabled hooks installed (4 total)"));
}

TEST_CASE("install_all skips a hook whose hard dependency did not install", "[registry][install]") {
    reset_mocks();
    LogCapture         log;
    MockRegistry       registry;
    mINI::INIStructure ini;
    auto               addrs = all_found();
    addrs.root.reset();

    registry.install_all<MockGame>(addrs, ini);

    CHECK_FALSE(called(Id::Root));
    CHECK_FALSE(called(Id::Child));
    CHECK_FALSE(registry.installed<ChildHook>());
    CHECK_FALSE(registry.enabled<ChildHook>());
    const auto text = log.finish();
    CHECK_THAT(
        text,
        ContainsSubstring("Hook 'Child': skipped (hard dependency 'Root' is not installed)"));
    CHECK_THAT(text,
               ContainsSubstring("Initialization complete: 2/4 enabled hooks installed (4 total)"));
}

TEST_CASE("install_all still installs a hook whose soft dependency did not install",
          "[registry][install]") {
    reset_mocks();
    MockRegistry       registry;
    mINI::INIStructure ini;
    auto               addrs = all_found();
    addrs.root.reset();

    registry.install_all<MockGame>(addrs, ini);

    CHECK(registry.installed<SoftHook>());
    CHECK(registry.enabled<SoftHook>());
}

TEST_CASE("install_all disables a hook whose install returns false", "[registry][install]") {
    reset_mocks();
    g_outcome.at(std::to_underlying(Id::Root)) = Outcome::Fail;
    LogCapture         log;
    MockRegistry       registry;
    mINI::INIStructure ini;

    registry.install_all<MockGame>(all_found(), ini);

    CHECK(called(Id::Root));
    CHECK_FALSE(registry.installed<RootHook>());
    CHECK_FALSE(registry.enabled<RootHook>());
    CHECK_FALSE(called(Id::Child));
    CHECK(registry.installed<SoftHook>());
    const auto text = log.finish();
    CHECK_THAT(text, ContainsSubstring("Hook 'Root': install failed"));
    CHECK_THAT(text,
               ContainsSubstring("Initialization complete: 2/4 enabled hooks installed (4 total)"));
}

TEST_CASE("install_all treats an install that faults as failed", "[registry][install]") {
    reset_mocks();
    g_outcome.at(std::to_underlying(Id::Root)) = Outcome::Fault;
    MockRegistry       registry;
    mINI::INIStructure ini;

    registry.install_all<MockGame>(all_found(), ini);

    CHECK(called(Id::Root));
    CHECK_FALSE(registry.installed<RootHook>());
    CHECK_FALSE(registry.enabled<RootHook>());
    CHECK_FALSE(called(Id::Child));
}

TEST_CASE("install_all leaves hooks turned off in [Hooks] uninstalled", "[registry][install]") {
    reset_mocks();
    LogCapture         log;
    MockRegistry       registry;
    mINI::INIStructure ini;
    ini["Hooks"]["Root"] = "false";

    registry.install_all<MockGame>(all_found(), ini);

    CHECK_FALSE(called(Id::Root));
    CHECK_FALSE(called(Id::Child));
    CHECK_FALSE(registry.enabled<ChildHook>());
    CHECK(registry.installed<SoftHook>());
    CHECK_THAT(log.finish(),
               ContainsSubstring("Initialization complete: 2/2 enabled hooks installed (4 total)"));
}

TEST_CASE("install_all names each missing optional pattern and installs anyway",
          "[registry][install]") {
    reset_mocks();
    LogCapture         log;
    MockRegistry       registry;
    mINI::INIStructure ini;
    auto               addrs = all_found();
    addrs.extra.reset();
    addrs.unscanned.reset();

    registry.install_all<MockGame>(addrs, ini);

    CHECK(registry.installed<OptionalHook>());
    CHECK(registry.enabled<OptionalHook>());
    const auto text = log.finish();
    CHECK_THAT(text,
               ContainsSubstring("Hook 'Optional': optional pattern 'ExtraSig' not found, part of "
                                 "this hook is inactive"));
    CHECK_THAT(text,
               ContainsSubstring("Hook 'Optional': optional pattern '<unscanned>' not found"));
}

TEST_CASE("install_all logs nothing about optional patterns that resolved", "[registry][install]") {
    reset_mocks();
    LogCapture         log;
    MockRegistry       registry;
    mINI::INIStructure ini;

    registry.install_all<MockGame>(all_found(), ini);

    const auto text = log.finish();
    CHECK_THAT(text, ContainsSubstring("Hook 'Optional': installed"));
    CHECK_THAT(text, !ContainsSubstring("optional pattern"));
}
