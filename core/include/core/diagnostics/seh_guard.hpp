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

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wlanguage-extension-token"

    /// Runs `Functor` under SEH; this is what a mid hook actually calls. Once `fault_filter()` has
    /// handled a fault, every later call returns at once for the rest of the session. After a
    /// single-address hook the original instructions still run, but instructions erased by the
    /// range `mem::hook::make` are no longer emulated.
    template<HookCallback Functor>
    void guarded_callback(safetyhook::Context &regs) {
        static std::atomic<bool> s_faulted {false};
        if (s_faulted.load(std::memory_order_relaxed)) {
            return;
        }
        __try {
            Functor {}(regs);
        } __except (fault_filter(GetExceptionInformation(), Functor::name)) {
            s_faulted.store(true, std::memory_order_relaxed);
            logger::get(Functor::name)->critical("Hook callback crashed — permanently disabled");
        }
    }

#pragma clang diagnostic pop

    /// Sets the thread's `hook_context` name to `hook_name`, then returns `fn(addrs)` under SEH. A
    /// fault that `fault_filter()` handles returns false.
    auto guarded_install(bool (*fn)(const void *), const void *addrs, std::string_view hook_name)
        -> bool;
} // namespace diagnostics
