#pragma once

#include <cstdint>

#include <array>
#include <optional>
#include <string_view>

#include "core/hooks/registry/config_base.hpp"
#include "core/hooks/registry/dep_list.hpp"

namespace test {
    /// Resolved addresses for mock hooks, with one field so pattern lists have a member type.
    struct MockAddrs {
        std::optional<std::uintptr_t> addr;
    };

    using MockField = std::optional<std::uintptr_t> MockAddrs::*;

    /// Base for a mock `hooks::HookTraits` specialization: no patterns, no config, and an install
    /// that succeeds. A specialization may hide `name` and `install`.
    template<typename HardDeps = hooks::dep_list<>, typename SoftDeps = hooks::dep_list<>>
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
} // namespace test
