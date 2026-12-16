#pragma once

#include <atomic>
#include <concepts>
#include <string_view>
#include <type_traits>

#include <excpt.h>

#include <safetyhook/context.hpp>

#include "core/logger.hpp"

#include "core/diagnostics/crash_report.hpp"

namespace diagnostics {
    /// A hook callback is default-constructed and called inside `__try`, which cannot unwind a
    /// destructor; its `name` labels the crash report and log.
    ///
    /// It may also have a static `on_fault()`, which runs once, on the faulting thread, right after
    /// the fault: no destructor of the frames the fault left has run, so it should release
    /// what the callback may still hold, such as a lock taken or a latch set. It must not fault
    /// itself, since nothing catches a fault there.
    template<typename F>
    concept HookCallback = std::default_initializable<F> && std::is_trivially_destructible_v<F> &&
                           requires(F f, safetyhook::Context &regs) {
                               { F::name } -> std::convertible_to<std::string_view>;
                               f(regs);
                           };

    /// A `HookCallback` with a static `on_fault()`.
    template<typename F>
    concept CleaningHookCallback = HookCallback<F> && requires { F::on_fault(); };

    /// A `HookCallback` for a hook that erases the instructions it replaces. `F::replay` must do
    /// exactly what the erased instructions did and nothing else; it is what still runs after the
    /// callback has faulted.
    template<typename F>
    concept ReplayingHookCallback = HookCallback<F> && requires(safetyhook::Context &regs) {
        { F::replay(regs) } -> std::same_as<void>;
    };

    /// Runs `Functor` under SEH; this is what a mid hook actually calls. Once `fault_filter()` has
    /// handled a fault, every later call skips `Functor` for the rest of the session: a
    /// `ReplayingHookCallback` runs only its `replay`, which stands in for the erased instructions,
    /// and any other callback returns at once, leaving the original instructions to run. A
    /// `CleaningHookCallback` gets its `on_fault()` called once, before any `replay`.
    template<HookCallback Functor>
    void guarded_callback(safetyhook::Context &regs) {
        static std::atomic<bool> s_faulted {false};
        if (s_faulted.load(std::memory_order_relaxed)) {
            if constexpr (ReplayingHookCallback<Functor>) {
                Functor::replay(regs);
            }
            return;
        }
        // A fault is caught after `Functor` may have changed `regs`, so `replay` runs on the
        // registers the hook was entered with.
        [[maybe_unused]] const safetyhook::Context entry = regs;
        __try {
            Functor {}(regs);
        } __except (fault_filter(GetExceptionInformation(), Functor::name)) {
            s_faulted.store(true, std::memory_order_relaxed);
            logger::crash().critical("{}: hook callback crashed, permanently disabled",
                                     Functor::name);
            if constexpr (CleaningHookCallback<Functor>) {
                Functor::on_fault();
            }
            if constexpr (ReplayingHookCallback<Functor>) {
                regs = entry;
                Functor::replay(regs);
            }
        }
    }

    namespace detail {
        /// The fault flag of `guarded_call<Functor>`, shared by every argument list.
        template<typename Functor>
        inline std::atomic<bool> g_call_faulted {false};
    } // namespace detail

    /// Runs `Functor(args...)` under SEH, for code that is entered through something other than a
    /// mid hook, such as a replaced vtable slot. The same rules as `guarded_callback` apply:
    /// `Functor` is default-constructed and trivially destructible, has a `name`, may have a static
    /// `on_fault()` that runs once on the faulting thread, and once `fault_filter()` has handled a
    /// fault it is never run again, whatever the arguments: the fault flag is per `Functor`, not
    /// per argument list. The arguments are taken by value and must be trivially destructible,
    /// since `__try` cannot unwind them. Returns whether `Functor` ran to the end; the caller
    /// decides what a skipped body means, for example calling the original function.
    template<typename Functor, typename... Args>
        requires(std::default_initializable<Functor> && std::is_trivially_destructible_v<Functor> &&
                 (std::is_trivially_destructible_v<Args> && ...) &&
                 requires(Args... args) {
                     { Functor::name } -> std::convertible_to<std::string_view>;
                     Functor {}(args...);
                 })
    auto guarded_call(Args... args) -> bool {
        if (detail::g_call_faulted<Functor>.load(std::memory_order_relaxed)) {
            return false;
        }
        bool ran = false;
        __try {
            Functor {}(args...);
            ran = true;
        } __except (fault_filter(GetExceptionInformation(), Functor::name)) {
            detail::g_call_faulted<Functor>.store(true, std::memory_order_relaxed);
            logger::crash().critical("{}: guarded call crashed, permanently disabled",
                                     Functor::name);
            if constexpr (requires { Functor::on_fault(); }) {
                Functor::on_fault();
            }
        }
        return ran;
    }

    /// Sets the thread's `hook_context` name to `hook_name`, then returns `fn(addrs)` under SEH. A
    /// fault that `fault_filter()` handles returns false.
    auto guarded_install(bool (*fn)(const void *), const void *addrs, std::string_view hook_name)
        -> bool;
} // namespace diagnostics
