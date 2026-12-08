// Must fail to compile: two hooks that depend on each other form a cycle.
// expect: static assertion failed.*Dependency cycle detected

#include "core/hooks/registry/dep_list.hpp"
#include "core/hooks/registry/hook_traits.hpp"
#include "core/hooks/registry/registry.hpp"

#include "mock_hook_traits.hpp"

namespace {
    using test::MockTraits;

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
