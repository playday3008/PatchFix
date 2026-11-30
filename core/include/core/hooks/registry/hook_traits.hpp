#pragma once

#include <concepts>
#include <string_view>
#include <utility>

#include <mini/ini.h>

namespace hooks {
    /// Describes one hook to the registry. Specialize it for each hook tag; `ValidHookTraits` lists
    /// the members a specialization must provide.
    template<typename Tag>
    struct HookTraits {
        static_assert(sizeof(Tag) == 0, "HookTraits<Tag> must be specialized for each hook");
    };

    /// The members the registry uses from `HookTraits<Tag>`. `hook_list` requires this of every
    /// hook it names, so a specialization that lacks a member fails at the game's `AllHooks`, with
    /// a note naming the member.
    template<typename Tag>
    concept ValidHookTraits = requires(mINI::INIStructure &ini) {
        { HookTraits<Tag>::name } -> std::convertible_to<std::string_view>;
        typename HookTraits<Tag>::hard_deps;
        typename HookTraits<Tag>::soft_deps;
        { HookTraits<Tag>::required_patterns };
        { HookTraits<Tag>::optional_patterns };
        typename HookTraits<Tag>::Addrs;
        {
            HookTraits<Tag>::install(std::declval<const typename HookTraits<Tag>::Addrs &>())
        } -> std::same_as<bool>;
        typename HookTraits<Tag>::Config;
        { std::declval<typename HookTraits<Tag>::Config &>().load_all(ini) } -> std::same_as<void>;
    };

    /// Optional `on_reload`, which applies new config values. `reload()` calls it on the watcher
    /// thread for every installed and enabled hook; `install_all()` does not, so `install` calls it
    /// itself when the hook needs its config applied up front.
    template<typename Tag>
    concept HasOnReload =
        requires(const HookTraits<Tag>::Config &cfg) { HookTraits<Tag>::on_reload(cfg); };

    /// Optional `on_disable`, which undoes what the hook changed in the game when `[Hooks]` turns
    /// it off at runtime. `reload()` calls it once per transition of an installed hook to
    /// disabled. Turning the hook back on needs no counterpart, since `on_reload` runs for every
    /// installed and enabled hook on each reload.
    ///
    /// It runs on the watcher thread after the enabled flag is cleared, but a callback that already
    /// read the flag may still be running on the game thread and can redo the change after
    /// `on_disable` undoes it.
    template<typename Tag>
    concept HasOnDisable = requires { HookTraits<Tag>::on_disable(); };
} // namespace hooks
