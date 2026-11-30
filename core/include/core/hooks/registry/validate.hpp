#pragma once

#include <type_traits>

#include "core/hooks/registry/dep_list.hpp"
#include "core/hooks/registry/hook_traits.hpp"

namespace hooks::detail {
    /// Whether `Tag` is one of the types in `List`, a `hook_list` or `dep_list`. False for any
    /// other `List`.
    template<typename Tag, typename List>
    constexpr bool is_in_list = false;

    template<typename Tag, typename... Ts>
    constexpr bool is_in_list<Tag, hook_list<Ts...>> = (std::is_same_v<Tag, Ts> || ...);

    template<typename Tag, typename... Ts>
    constexpr bool is_in_list<Tag, dep_list<Ts...>> = (std::is_same_v<Tag, Ts> || ...);

    /// Whether no member pointer appears in both `required_patterns` and `optional_patterns` of
    /// `HookTraits<Tag>`.
    // A field listed as both required and optional would be reported missing by
    // the optional pass even though the hook could not have installed without it.
    template<typename Tag>
    constexpr auto patterns_are_disjoint() -> bool {
        for (auto req : HookTraits<Tag>::required_patterns) {
            for (auto opt : HookTraits<Tag>::optional_patterns) {
                if (req == opt) {
                    return false;
                }
            }
        }
        return true;
    }

    /// Compile-time checks on one hook's traits, run by instantiating the type. Fails the build if
    /// a hard or soft dependency of `Tag` is missing from `All` or is `Tag` itself, or if a pattern
    /// is listed as both required and optional.
    /// @tparam All The registry's full `hook_list`.
    template<typename Tag, typename All>
    struct validate_hook_deps {
        /// Whether every type in the `dep_list` is in `All`.
        template<typename... Deps>
        static constexpr auto check_all(dep_list<Deps...> /*unused*/) -> bool {
            if constexpr (sizeof...(Deps) == 0) {
                return true;
            } else {
                return (is_in_list<Deps, All> && ...);
            }
        }

        static_assert(check_all(typename HookTraits<Tag>::hard_deps {}),
                      "Hard dependency references a hook not in AllHooks");
        static_assert(check_all(typename HookTraits<Tag>::soft_deps {}),
                      "Soft dependency references a hook not in AllHooks");
        static_assert(!is_in_list<Tag, typename HookTraits<Tag>::hard_deps>,
                      "Hook cannot hard-depend on itself");
        static_assert(!is_in_list<Tag, typename HookTraits<Tag>::soft_deps>,
                      "Hook cannot soft-depend on itself");
        static_assert(patterns_are_disjoint<Tag>(),
                      "A pattern cannot be both required and optional");
    };
} // namespace hooks::detail
