#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <array>
#include <optional>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

#include "core/hooks/registry/config_base.hpp"
#include "core/hooks/registry/dep_list.hpp"
#include "core/hooks/registry/hook_traits.hpp"
#include "core/hooks/registry/registry.hpp"

namespace {
    struct MockAddrs {
        std::optional<std::uintptr_t> addr;
    };

    using MockField = std::optional<std::uintptr_t> MockAddrs::*;

    template<typename HardDeps, typename SoftDeps = hooks::dep_list<>>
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

    struct ChainA {};
    struct ChainB {};
    struct ChainC {};

    struct DiamondTop {};
    struct DiamondLeft {};
    struct DiamondRight {};
    struct DiamondBottom {};

    struct SoftBase {};
    struct SoftUser {};

    struct Free1 {};
    struct Free2 {};
    struct Free3 {};
} // namespace

namespace hooks {
    template<>
    struct HookTraits<ChainA> : MockTraits<dep_list<>> {};
    template<>
    struct HookTraits<ChainB> : MockTraits<dep_list<ChainA>> {};
    template<>
    struct HookTraits<ChainC> : MockTraits<dep_list<ChainB>> {};

    template<>
    struct HookTraits<DiamondTop> : MockTraits<dep_list<>> {};
    template<>
    struct HookTraits<DiamondLeft> : MockTraits<dep_list<DiamondTop>> {};
    template<>
    struct HookTraits<DiamondRight> : MockTraits<dep_list<DiamondTop>> {};
    template<>
    struct HookTraits<DiamondBottom> : MockTraits<dep_list<DiamondLeft, DiamondRight>> {};

    template<>
    struct HookTraits<SoftBase> : MockTraits<dep_list<>> {};
    template<>
    struct HookTraits<SoftUser> : MockTraits<dep_list<>, dep_list<SoftBase>> {};

    template<>
    struct HookTraits<Free1> : MockTraits<dep_list<>> {};
    template<>
    struct HookTraits<Free2> : MockTraits<dep_list<>> {};
    template<>
    struct HookTraits<Free3> : MockTraits<dep_list<>> {};
} // namespace hooks

namespace {
    template<typename List>
    using Ops = hooks::detail::RegistryOps<List>;

    /// Position of `Tag` in the install order of `List`.
    template<typename List, typename Tag>
    constexpr auto position() -> std::size_t {
        constexpr auto &order = Ops<List>::install_order;
        return static_cast<std::size_t>(
            std::ranges::find(order, Ops<List>::template hook_idx<Tag>) - order.begin());
    }

    /// Whether the install order of `List` holds every hook exactly once.
    template<typename List>
    constexpr auto is_permutation() -> bool {
        auto order = Ops<List>::install_order;
        std::ranges::sort(order);
        for (std::size_t i = 0; i < order.size(); ++i) {
            if (order.at(i) != i) {
                return false;
            }
        }
        return true;
    }

    // Listed dependents first, so list order alone cannot satisfy the dependencies.
    using Chain = hooks::hook_list<ChainC, ChainB, ChainA>;
    static_assert(is_permutation<Chain>());
    static_assert(position<Chain, ChainA>() == 0);
    static_assert(position<Chain, ChainB>() == 1);
    static_assert(position<Chain, ChainC>() == 2);

    using Diamond = hooks::hook_list<DiamondBottom, DiamondRight, DiamondLeft, DiamondTop>;
    static_assert(is_permutation<Diamond>());
    static_assert(position<Diamond, DiamondTop>() == 0);
    static_assert(position<Diamond, DiamondBottom>() == 3);

    using Soft = hooks::hook_list<SoftUser, SoftBase>;
    static_assert(is_permutation<Soft>());
    static_assert(position<Soft, SoftBase>() < position<Soft, SoftUser>());

    // With no dependencies the order is the list order.
    using Free = hooks::hook_list<Free2, Free3, Free1>;
    static_assert(is_permutation<Free>());
    static_assert(position<Free, Free2>() == 0);
    static_assert(position<Free, Free3>() == 1);
    static_assert(position<Free, Free1>() == 2);
} // namespace

TEST_CASE("install_order verified at compile time", "[topo_sort]") {
    SUCCEED("The static_asserts above passed");
}
