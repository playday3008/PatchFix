#pragma once

#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <array>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include <mini/ini.h>

#include "core/logger.hpp"

#include "core/diagnostics/crash_journal.hpp"
#include "core/diagnostics/hook_context.hpp"
#include "core/diagnostics/seh_guard.hpp"
#include "core/hooks/registry/dep_list.hpp"
#include "core/hooks/registry/hook_traits.hpp"
#include "core/hooks/registry/parsers.hpp"
#include "core/hooks/registry/validate.hpp"

// registry.hpp includes this file at its end; the cycle is intentional.
#include "core/hooks/registry/registry.hpp" // NOLINT(misc-header-include-cycle)

namespace hooks::detail {
    /// Which hooks `RegistryOps::apply_enabled_flags` may store enabled.
    enum class EnableFilter : std::uint8_t {
        Any,           ///< Every hook the INI enables.
        InstalledOnly, ///< Only hooks that are also installed.
    };

    /// Compile-time dependency graph and type-erased per-hook operations behind
    /// `Registry<HookList>`. Instantiating it fails to compile when any hook fails
    /// `validate_hook_deps` or the dependency graph has a cycle.
    template<typename HookList>
    struct RegistryOps {
        /// Instantiates `validate_hook_deps` for every hook in the list, so its static asserts
        /// fire at compile time. Always true when it compiles.
        template<typename... Tags>
        static constexpr auto validate_all(hook_list<Tags...> /*unused*/) -> bool {
            return (sizeof(validate_hook_deps<Tags, HookList>) && ...);
        }

        static_assert(validate_all(HookList {}));

        /// Position of `Tag` in `Tags`, or `sizeof...(Tags)` when it is absent. `validate_all`
        /// already rejects a dependency outside `HookList`, so the fallback is never used.
        template<typename Tag, typename... Tags>
        static constexpr auto hook_idx_in(hook_list<Tags...> /*unused*/) -> std::size_t {
            constexpr std::array matches = {std::is_same_v<Tag, Tags>...};
            for (std::size_t i = 0; i < sizeof...(Tags); ++i) {
                if (matches.at(i)) {
                    return i;
                }
            }
            return sizeof...(Tags);
        }

        /// Index of `Tag` in `HookList`; the same index selects its entry in every per-hook array
        /// here.
        template<typename Tag>
        static constexpr std::size_t hook_idx = hook_idx_in<Tag>(HookList {});

        /// `HookList` indices of the dependencies `HookTraits<Tag>` declares. The arrays are static
        /// so the spans in `HookOps` and the `build_*_deps` tables can point at them.
        template<typename Tag>
        struct DepIndices {
            /// Maps `HookTraits<Tag>::hard_deps` to their indices, in declaration order.
            static constexpr auto compute_hard() {
                return []<typename... Deps>(dep_list<Deps...>) -> auto {
                    return std::array<std::size_t, sizeof...(Deps)> {hook_idx<Deps>...};
                }(typename HookTraits<Tag>::hard_deps {});
            }
            /// Maps `HookTraits<Tag>::soft_deps` to their indices, in declaration order.
            static constexpr auto compute_soft() {
                return []<typename... Deps>(dep_list<Deps...>) -> auto {
                    return std::array<std::size_t, sizeof...(Deps)> {hook_idx<Deps>...};
                }(typename HookTraits<Tag>::soft_deps {});
            }
            /// Backs `HookOps::hard_deps` for this hook.
            static constexpr auto hard = compute_hard();
            /// Backs `HookOps::soft_deps` for this hook.
            static constexpr auto soft = compute_soft();
        };

        template<typename... Tags>
        static constexpr auto hook_list_size(hook_list<Tags...> /*unused*/) -> std::size_t {
            return sizeof...(Tags);
        }

        /// Number of hooks in `HookList`, and the size of every per-hook array here.
        static constexpr std::size_t N = hook_list_size(HookList {});

        /// Hard dependency indices of every hook, indexed by `hook_idx`.
        template<typename... Tags>
        static constexpr auto build_hard_deps(hook_list<Tags...> /*unused*/) {
            return std::array<std::span<const std::size_t>, sizeof...(Tags)> {
                DepIndices<Tags>::hard...};
        }

        /// Soft dependency indices of every hook, indexed by `hook_idx`.
        template<typename... Tags>
        static constexpr auto build_soft_deps(hook_list<Tags...> /*unused*/) {
            return std::array<std::span<const std::size_t>, sizeof...(Tags)> {
                DepIndices<Tags>::soft...};
        }

        /// Orders the hooks with Kahn's algorithm, treating hard and soft dependencies alike as
        /// edges from dependency to dependent. The queue is FIFO and seeded in `HookList`
        /// order, so the result is deterministic.
        /// @return The order, and how many hooks it holds. A count below `N` means a cycle: the
        ///         hooks on it, and every hook that depends on them, are missing from the order.
        static constexpr auto topo_sort() -> std::pair<std::array<std::size_t, N>, std::size_t> {
            auto hard = build_hard_deps(HookList {});
            auto soft = build_soft_deps(HookList {});

            std::array<std::size_t, N>                in_degree {};
            std::array<std::array<std::size_t, N>, N> adj {};
            std::array<std::size_t, N>                adj_count {};

            for (std::size_t i = 0; i < N; ++i) {
                for (auto dep : hard.at(i)) {
                    adj.at(dep).at(adj_count.at(dep)++) = i;
                    in_degree.at(i)++;
                }
                for (auto dep : soft.at(i)) {
                    adj.at(dep).at(adj_count.at(dep)++) = i;
                    in_degree.at(i)++;
                }
            }

            std::array<std::size_t, N> queue {};
            std::size_t                front = 0;
            std::size_t                back  = 0;

            for (std::size_t i = 0; i < N; ++i) {
                if (in_degree.at(i) == 0) {
                    queue.at(back++) = i;
                }
            }

            std::array<std::size_t, N> order {};
            std::size_t                count = 0;

            while (front < back) {
                auto u            = queue.at(front++);
                order.at(count++) = u;
                for (std::size_t i = 0; i < adj_count.at(u); ++i) {
                    auto v = adj.at(u).at(i);
                    if (--in_degree.at(v) == 0) {
                        queue.at(back++) = v;
                    }
                }
            }

            return {order, count};
        }

        /// `topo_sort()` evaluated once; the assert below rejects a graph with a cycle.
        static constexpr auto sorted_result = topo_sort();
        static_assert(sorted_result.second == N, "Dependency cycle detected in hook graph");
        /// Hook indices ordered so every hard and soft dependency comes before the hooks that
        /// depend on it.
        static constexpr auto install_order = sorted_result.first;

        /// One hook's operations behind plain function pointers, so the registry can loop over
        /// hooks of different tag types at runtime. `check_required_fn`, `report_optional_fn` and
        /// `do_install_fn` are null when built without a `Data` type, as `reload` does.
        struct HookOps {
            /// `HookTraits<Tag>::name`, used in every log line and as the `[Hooks]` key.
            std::string_view name;
            /// `hook_idx<Tag>`, the hook's position in `HookList` and in the ops array.
            std::size_t index {};
            /// Indices of the hard dependencies, viewing the static `DepIndices<Tag>::hard`.
            std::span<const std::size_t> hard_deps;
            /// Indices of the soft dependencies, viewing the static `DepIndices<Tag>::soft`.
            std::span<const std::size_t> soft_deps;

            /// Loads the hook's `Config` fields from `ini` through `load_all`.
            void (*load_config)(Registry<HookList> &r, mINI::INIStructure &ini) {};
            /// The hook's `[Hooks]` key, or true when the key or the section is absent.
            bool (*read_enabled)(mINI::INIStructure &ini) {};
            /// True when every `required_patterns` entry in the `Data::ResolvedAddresses` that
            /// `addrs` points at resolved.
            bool (*check_required_fn)(const void *addrs) {};
            /// Logs a warning naming each `optional_patterns` entry that did not resolve.
            void (*report_optional_fn)(const void *addrs, std::string_view hook_name) {};
            /// Calls `HookTraits<Tag>::install` with the `Data::ResolvedAddresses` that `addrs`
            /// points at and returns its result.
            bool (*do_install_fn)(const void *addrs) {};
            void (*set_installed)(Registry<HookList> &r, bool val) {};
            /// Sets the enabled flag without calling `on_disable`.
            void (*set_enabled)(Registry<HookList> &r, bool val) {};
            bool (*is_enabled)(const Registry<HookList> &r) {};
            bool (*is_installed)(const Registry<HookList> &r) {};
            /// Calls `on_reload` with the hook's config, or does nothing when the hook has none.
            void (*call_on_reload)(Registry<HookList> &r) {};
            /// Calls `on_disable`, or does nothing when the hook has none.
            void (*call_on_disable)() {};
        };

        /// Resolves a pattern member pointer back to the signature name the scan used, so a missing
        /// optional can be reported as something the user can grep for in the log rather than an
        /// opaque field. Alternatives for the same field are joined with `|`. Returns
        /// `"<unscanned>"` when no entry in `Data::scan_entries` matches.
        template<typename Data>
        static auto pattern_name(auto field) -> std::string {
            std::string names;
            for (const auto &entry : Data::scan_entries) {
                if (entry.field == field) {
                    if (!names.empty()) {
                        names += '|';
                    }
                    names += entry.name;
                }
            }
            return names.empty() ? "<unscanned>" : names;
        }

        /// Builds the `HookOps` for `Tag`.
        /// @tparam Data The game's `game_data` type, which supplies `ResolvedAddresses` and
        ///         `scan_entries`. With the default `void`, the three address-taking pointers are
        ///         left null.
        template<typename Tag, typename Data = void>
        static auto make_ops() -> HookOps {
            return HookOps {
                .name      = HookTraits<Tag>::name,
                .index     = hook_idx<Tag>,
                .hard_deps = DepIndices<Tag>::hard,
                .soft_deps = DepIndices<Tag>::soft,

                .load_config = [](Registry<HookList> &r, mINI::INIStructure &ini) -> void {
                    r.template config<Tag>().load_all(ini);
                },
                // Hooks default to enabled, so an absent [Hooks] section or a
                // deleted key restores that rather than freezing the value the
                // key had before it was removed.
                .read_enabled = [](mINI::INIStructure &ini) -> bool {
                    const std::string key(HookTraits<Tag>::name);
                    const auto        hooks = ini.get("Hooks");
                    return hooks.has(key) ? default_parser<bool> {}(hooks.get(key)) : true;
                },

                .check_required_fn = []() -> bool (*)(const void *) {
                    if constexpr (!std::is_void_v<Data>) {
                        return +[](const void *raw) -> bool {
                            const auto &addrs = *static_cast<const Data::ResolvedAddresses *>(raw);
                            return std::ranges::all_of(HookTraits<Tag>::required_patterns,
                                                       [&](auto f) -> bool {
                                                           return (addrs.*f).has_value();
                                                       });
                        };
                    } else {
                        return static_cast<bool (*)(const void *)>(nullptr);
                    }
                }(),

                // An optional pattern that did not resolve is not a failure, but
                // it does mean the hook installed with part of its behaviour
                // absent. Saying so is the difference between a feature the user
                // knows is unavailable and one that looks broken.
                .report_optional_fn = []() -> void (*)(const void *, std::string_view) {
                    if constexpr (!std::is_void_v<Data>) {
                        return +[](const void *raw, std::string_view hook_name) -> void {
                            const auto &addrs = *static_cast<const Data::ResolvedAddresses *>(raw);
                            for (auto f : HookTraits<Tag>::optional_patterns) {
                                if (!(addrs.*f).has_value()) {
                                    logger::get()->warn(
                                        "Hook '{}': optional pattern '{}' not found, "
                                        "part of this hook is inactive",
                                        hook_name,
                                        pattern_name<Data>(f));
                                }
                            }
                        };
                    } else {
                        return static_cast<void (*)(const void *, std::string_view)>(nullptr);
                    }
                }(),

                .do_install_fn = []() -> bool (*)(const void *) {
                    if constexpr (!std::is_void_v<Data>) {
                        return +[](const void *raw) -> bool {
                            const auto &addrs = *static_cast<const Data::ResolvedAddresses *>(raw);
                            return HookTraits<Tag>::install(addrs);
                        };
                    } else {
                        return static_cast<bool (*)(const void *)>(nullptr);
                    }
                }(),

                .set_installed = [](Registry<HookList> &r, bool val) -> void {
                    r.template set_installed<Tag>(val);
                },
                .set_enabled = [](Registry<HookList> &r, bool val) -> void {
                    r.template set_enabled<Tag>(val);
                },
                .is_enabled = [](const Registry<HookList> &r) -> bool {
                    return r.template enabled<Tag>();
                },
                .is_installed = [](const Registry<HookList> &r) -> bool {
                    return r.template installed<Tag>();
                },
                .call_on_reload = [](Registry<HookList> &r) -> void {
                    if constexpr (HasOnReload<Tag>) {
                        HookTraits<Tag>::on_reload(r.template config<Tag>());
                    }
                },
                .call_on_disable = []() -> void {
                    if constexpr (HasOnDisable<Tag>) {
                        HookTraits<Tag>::on_disable();
                    }
                },
            };
        }

        /// Builds the `HookOps` of every hook, indexed by `hook_idx`. `Data` is passed through to
        /// `make_ops`.
        template<typename Data = void, typename... Tags>
        static auto make_all_ops(hook_list<Tags...> /*unused*/)
            -> std::array<HookOps, sizeof...(Tags)> {
            return {make_ops<Tags, Data>()...};
        }

        /// Reads each hook's enabled flag from the `[Hooks]` section of `ini` (an absent key means
        /// enabled), then disables every hook with a disabled hard dependency, transitively. Each
        /// flag is stored once, so a hook callback never sees an intermediate value.
        static void apply_enabled_flags(Registry<HookList>           &reg,
                                        const std::array<HookOps, N> &ops,
                                        mINI::INIStructure           &ini,
                                        EnableFilter                  filter) {
            std::array<bool, N> enabled_flags {};
            for (std::size_t i = 0; i < N; ++i) {
                enabled_flags.at(i) = ops.at(i).read_enabled(ini);
            }
            cascade_disable(ops, enabled_flags);
            for (std::size_t i = 0; i < N; ++i) {
                ops.at(i).set_enabled(reg,
                                      enabled_flags.at(i) && (filter == EnableFilter::Any ||
                                                              ops.at(i).is_installed(reg)));
            }
        }

        /// The first hard dependency of `op` that did not end up installed, or null when every one
        /// of them did.
        static auto first_unmet_hard_dep(const Registry<HookList>     &reg,
                                         const std::array<HookOps, N> &ops,
                                         const HookOps                &op) -> const HookOps                *{
            for (auto dep : op.hard_deps) {
                if (!ops.at(dep).is_installed(reg)) {
                    return &ops.at(dep);
                }
            }
            return nullptr;
        }

        /// Clears `enabled` for every hook with a disabled hard dependency, transitively, logging
        /// each hook it clears.
        static void
            cascade_disable(const std::array<HookOps, N> &ops, std::array<bool, N> &enabled) {
            bool changed = true;
            while (changed) {
                changed = false;
                for (std::size_t i = 0; i < N; ++i) {
                    if (!enabled.at(i)) {
                        continue;
                    }
                    for (auto dep : ops.at(i).hard_deps) {
                        if (!enabled.at(dep)) {
                            logger::get()->info(
                                "Hook '{}': disabled (hard dependency '{}' is disabled)",
                                ops.at(i).name,
                                ops.at(dep).name);
                            enabled.at(i) = false;
                            changed       = true;
                            break;
                        }
                    }
                }
            }
        }
    };
} // namespace hooks::detail

namespace hooks {
    template<typename HookList>
    template<typename Data>
    void Registry<HookList>::install_all(const Data::ResolvedAddresses &addrs,
                                         mINI::INIStructure            &ini) {
        using Ops = detail::RegistryOps<HookList>;

        static const auto ops = Ops::template make_all_ops<Data>(HookList {});

        logger::get()->trace("install_all: loading configs");
        for (const auto &op : ops) {
            op.load_config(*this, ini);
        }

        logger::get()->trace("install_all: loading enabled flags");
        Ops::apply_enabled_flags(*this, ops, ini, detail::EnableFilter::Any);

        logger::get()->trace("install_all: installing in dependency order");

        int installed_count = 0;
        int enabled_count   = 0;
        for (auto idx : Ops::install_order) {
            const auto &op = ops.at(idx);

            if (!op.is_enabled(*this)) {
                logger::get()->info("Hook '{}': disabled", op.name);
                continue;
            }
            ++enabled_count;

            // The install order is topological, so a hard dependency has already
            // had its turn by now. cascade_disable only propagates config-driven
            // disables; a dependency whose patterns were missing or whose install
            // failed leaves dependents to run against state nothing maintains.
            if (const auto *unmet = Ops::first_unmet_hard_dep(*this, ops, op)) {
                logger::get()->warn("Hook '{}': skipped (hard dependency '{}' is not installed)",
                                    op.name,
                                    unmet->name);
                op.set_enabled(*this, false);
                continue;
            }

            if (!op.check_required_fn(&addrs)) {
                logger::get()->warn("Hook '{}': missing required patterns, skipping", op.name);
                op.set_enabled(*this, false);
                continue;
            }

            diagnostics::hook_context::set_name(op.name);
            if (diagnostics::guarded_install(op.do_install_fn, &addrs, op.name)) {
                op.set_installed(*this, true);
                logger::get()->info("Hook '{}': installed", op.name);
                op.report_optional_fn(&addrs, op.name);
                diagnostics::crash_journal::write_hook_installed(op.name);
                ++installed_count;
            } else {
                logger::get()->warn("Hook '{}': install failed", op.name);
                op.set_enabled(*this, false);
            }
            diagnostics::hook_context::set_name({});
        }

        logger::get()->info("Initialization complete: {}/{} enabled hooks installed ({} total)",
                            installed_count,
                            enabled_count,
                            Ops::N);
    }

    template<typename HookList>
    void Registry<HookList>::reload(mINI::INIStructure &ini) {
        using Ops = detail::RegistryOps<HookList>;

        static const auto ops = Ops::make_all_ops(HookList {});

        logger::get()->info("Config reload...");

        for (const auto &op : ops) {
            op.load_config(*this, ini);
        }
        logger::get()->trace("reload: configs loaded");

        std::array<bool, Ops::N> was_enabled {};
        for (std::size_t i = 0; i < Ops::N; ++i) {
            was_enabled.at(i) = ops.at(i).is_enabled(*this);
        }

        Ops::apply_enabled_flags(*this, ops, ini, detail::EnableFilter::InstalledOnly);

        // The callbacks run on the watcher thread, where the hook-name context
        // is unset, so any byte they patch would go unrecorded in the patch
        // registry and a later fault there would be reported as unattributed.
        //
        // Hooks just turned off are undone in reverse install order, so a hook
        // is undone before the hooks it depends on.
        for (auto idx : std::views::reverse(Ops::install_order)) {
            const auto &op = ops.at(idx);
            if (op.is_installed(*this) && was_enabled.at(idx) && !op.is_enabled(*this)) {
                logger::get()->trace("reload: calling on_disable for '{}'", op.name);
                diagnostics::hook_context::set_name(op.name);
                op.call_on_disable();
                diagnostics::hook_context::set_name({});
            }
        }

        for (const auto &op : ops) {
            if (op.is_installed(*this) && op.is_enabled(*this)) {
                logger::get()->trace("reload: calling on_reload for '{}'", op.name);
                diagnostics::hook_context::set_name(op.name);
                op.call_on_reload(*this);
                diagnostics::hook_context::set_name({});
            }
        }

        logger::get()->info("Config reloaded");
    }
} // namespace hooks
