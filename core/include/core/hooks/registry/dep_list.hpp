#pragma once

#include "core/hooks/registry/hook_traits.hpp"

namespace hooks {
    /// Hook tags named by `hard_deps` or `soft_deps`. Both order installation. A hook is skipped
    /// when a hard dependency is disabled or did not install, and is disabled at runtime when
    /// `[Hooks]` turns a hard dependency off.
    template<typename... Ts>
    struct dep_list {};

    /// A game's `AllHooks`, the set of hooks one `Registry` manages.
    template<ValidHookTraits... Ts>
    struct hook_list {};
} // namespace hooks
