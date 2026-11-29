#pragma once

#include <atomic>
#include <tuple>
#include <utility>

#include <mini/ini.h>

#include "core/hooks/registry/dep_list.hpp"
#include "core/hooks/registry/hook_traits.hpp"

namespace hooks::detail {
    /// Runtime state of one hook, stored in `Registry` and reached through its accessors.
    template<typename Tag>
    struct HookState {
        /// Settings, loaded from the INI by `install_all` and again by every `reload`.
        HookTraits<Tag>::Config config;
        /// Set from `[Hooks]`, then cleared by a disabled hard dependency or a skipped or failed
        /// install.
        std::atomic<bool> enabled {true};
        /// Set once by `install_all` after a successful `install` and never cleared. Written on the
        /// init thread, read on the watcher thread during reload.
        std::atomic<bool> installed {false};
    };

    /// Maps a `hook_list` to the tuple type `Registry` stores. Undefined for anything else.
    template<typename List>
    struct make_storage;

    /// One `HookState` per hook, in `hook_list` order.
    template<typename... Tags>
    struct make_storage<hook_list<Tags...>> {
        using type = std::tuple<HookState<Tags>...>; ///< Indexed by `HookState<Tag>` type.
    };
} // namespace hooks::detail

namespace hooks {
    /// Owns the config and the enabled and installed flags of every hook in `HookList`.
    template<typename HookList>
    class Registry {
        /// `std::tuple` of one `detail::HookState` per hook, indexed by type.
        using Storage = detail::make_storage<HookList>::type;
        /// Every hook's state, written by `install_all` and `reload` and read from hook callbacks.
        Storage states_;

      public:
        /// The `hook_list` this registry was instantiated with.
        using hook_list_type = HookList;

        /// Loads every config and `[Hooks]` flag from `ini`, then installs the enabled hooks in
        /// dependency order. A hook whose required patterns are missing, whose hard dependency did
        /// not install, or whose `install` returns false or faults is logged and left
        /// disabled. Call it once, on the init thread.
        ///
        /// Takes the whole `game_data` rather than just `ResolvedAddresses`: the scan entries are
        /// what map a pattern member pointer back to the signature name, which is the only thing
        /// worth printing to a user.
        template<typename Data>
        void install_all(const Data::ResolvedAddresses &addrs, mINI::INIStructure &ini);

        /// Re-reads every config and `[Hooks]` flag from `ini` and runs `on_disable` and
        /// `on_reload` callbacks. Nothing is installed or uninstalled: a hook that was not
        /// installed at startup stays inactive until the next launch.
        void reload(mINI::INIStructure &ini);

        /// False when `[Hooks]` turns the hook or one of its hard dependencies off. Hook callbacks
        /// check it to go inert after a runtime disable. `install_all` also clears it for a hook it
        /// skips or fails to install, but the next `reload` sets it from `[Hooks]` again.
        template<typename Tag>
        [[nodiscard]] auto enabled() const -> bool {
            return std::get<detail::HookState<Tag>>(states_).enabled.load(
                std::memory_order_relaxed);
        }

        /// The hook's `Config`, const when the registry is. Read its fields through `get()`; the
        /// watcher thread overwrites them on reload.
        template<typename Tag, typename Self>
        auto config(this Self &&self) -> auto & {
            return std::get<detail::HookState<Tag>>(std::forward<Self>(self).states_).config;
        }

        /// Overwrites the enabled flag without running `on_disable` or `on_reload`. `install_all`
        /// and `reload` use it, and the next `reload` recomputes the flag from `[Hooks]`.
        template<typename Tag>
        void set_enabled(bool val) {
            std::get<detail::HookState<Tag>>(states_).enabled.store(val, std::memory_order_relaxed);
        }

        /// Records whether the hook's `install` succeeded; only `install_all` sets it in normal
        /// use.
        template<typename Tag>
        void set_installed(bool val) {
            std::get<detail::HookState<Tag>>(states_).installed.store(val,
                                                                      std::memory_order_relaxed);
        }

        /// True once `install_all` installed the hook. Hooks are never uninstalled, so it stays
        /// true for the life of the process.
        template<typename Tag>
        [[nodiscard]] auto installed() const -> bool {
            return std::get<detail::HookState<Tag>>(states_).installed.load(
                std::memory_order_relaxed);
        }
    };
} // namespace hooks

#include "core/hooks/registry/registry_impl.hpp" // IWYU pragma: keep
