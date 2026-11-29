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
    template<typename F>
    concept HookCallback = std::default_initializable<F> && std::is_trivially_destructible_v<F> &&
                           requires(F f, safetyhook::Context &regs) {
                               { F::name } -> std::convertible_to<std::string_view>;
                               f(regs);
                           };

    /// A `HookCallback` for a hook that erases the instructions it replaces. `F::replay` must do
    /// exactly what the erased instructions did and nothing else; it is what still runs after the
    /// callback has faulted.
    template<typename F>
    concept ReplayingHookCallback = HookCallback<F> && requires(safetyhook::Context &regs) {
        { F::replay(regs) } -> std::same_as<void>;
    };

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wlanguage-extension-token"

    /// Runs `Functor` under SEH; this is what a mid hook actually calls. Once `fault_filter()` has
    /// handled a fault, every later call skips `Functor` for the rest of the session: a
    /// `ReplayingHookCallback` runs only its `replay`, which stands in for the erased instructions,
    /// and any other callback returns at once, leaving the original instructions to run.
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
            logger::get(Functor::name)->critical("Hook callback crashed — permanently disabled");
            if constexpr (ReplayingHookCallback<Functor>) {
                regs = entry;
                Functor::replay(regs);
            }
        }
    }

#pragma clang diagnostic pop

    /// Sets the thread's `hook_context` name to `hook_name`, then returns `fn(addrs)` under SEH. A
    /// fault that `fault_filter()` handles returns false.
    auto guarded_install(bool (*fn)(const void *), const void *addrs, std::string_view hook_name)
        -> bool;
} // namespace diagnostics
