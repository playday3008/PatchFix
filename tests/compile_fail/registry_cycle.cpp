// Must fail to compile: two hooks that depend on each other form a cycle.

#include <cstdint>

#include <array>
#include <optional>
#include <string_view>

#include "core/hooks/registry/config_base.hpp"
#include "core/hooks/registry/dep_list.hpp"
#include "core/hooks/registry/hook_traits.hpp"
#include "core/hooks/registry/registry.hpp"

namespace {
    struct MockAddrs {
        std::optional<std::uintptr_t> addr;
    };

    using MockField = std::optional<std::uintptr_t> MockAddrs::*;

    template<typename HardDeps, typename SoftDeps>
    struct MockTraits {
        using Addrs     = MockAddrs;
        using Config    = hooks::empty_config;
        using hard_deps = HardDeps;
        using soft_deps = SoftDeps;

        static constexpr std::string_view name              = "Mock";
        static constexpr auto             required_patterns = std::array<MockField, 0> {};
        static constexpr auto             optional_patterns = std::array<MockField, 0> {};

        static auto install(const Addrs & /*addrs*/) -> bool { return true; }
    };

    struct First {};
    struct Second {};
} // namespace

namespace hooks {
    template<>
    struct HookTraits<First> : MockTraits<dep_list<Second>, dep_list<>> {};
    // A soft edge closes the cycle as well as a hard one would.
    template<>
    struct HookTraits<Second> : MockTraits<dep_list<>, dep_list<First>> {};
} // namespace hooks

static_assert(sizeof(hooks::detail::RegistryOps<hooks::hook_list<First, Second>>) > 0);
