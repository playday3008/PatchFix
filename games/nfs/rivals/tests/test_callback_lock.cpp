#include <mutex>
#include <string_view>
#include <thread>

#include <Windows.h>

#include <catch2/catch_test_macros.hpp>

#include <safetyhook/context.hpp>

#include "core/diagnostics/seh_guard.hpp"

#include "games/nfs/rivals/callback_lock.hpp"

namespace {
    using games::nfs::rivals::CallbackMutex;
    using games::nfs::rivals::CallbackScope;
    using games::nfs::rivals::release_after_fault;

    // Whether another thread could take `mutex` now.
    template<typename Mutex>
    auto free_elsewhere(Mutex &mutex) -> bool {
        bool free = false;
        std::jthread([&mutex, &free] -> void {
            free = mutex.try_lock();
            if (free) {
                mutex.unlock();
            }
        }).join();
        return free;
    }

    void fault() {
        RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
    }

    // The faulting callbacks are templates for one type per test: a callback that faulted once is
    // skipped from then on.

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wglobal-constructors"
    CallbackMutex<std::mutex>           g_plain;
    CallbackMutex<std::recursive_mutex> g_recursive;
#pragma clang diagnostic pop

    struct FaultHoldingPlain {
        static constexpr std::string_view name = "test/FaultHoldingPlain";
        [[maybe_unused]] static void      operator()([[maybe_unused]] safetyhook::Context &regs) {
            const CallbackScope                               scope;
            const std::scoped_lock<CallbackMutex<std::mutex>> lock(g_plain);
            fault();
        }
        [[maybe_unused]] static void on_fault() { release_after_fault(); }
    };

    template<int Test>
    struct FaultHoldingRecursive {
        static constexpr std::string_view name = "test/FaultHoldingRecursive";
        static void                       operator()([[maybe_unused]] safetyhook::Context &regs) {
            const CallbackScope                                         scope;
            const std::scoped_lock<CallbackMutex<std::recursive_mutex>> outer(g_recursive);
            {
                const std::scoped_lock<CallbackMutex<std::recursive_mutex>> inner(g_recursive);
                fault();
            }
        }
        static void on_fault() { release_after_fault(); }
    };

    template<int Test>
    struct FaultHoldingNothing {
        static constexpr std::string_view name = "test/FaultHoldingNothing";
        static void                       operator()([[maybe_unused]] safetyhook::Context &regs) {
            const CallbackScope scope;
            fault();
        }
        static void on_fault() { release_after_fault(); }
    };

    // Holds the recursive lock while it runs a callback that takes it again and faults, as a
    // hook can be re-entered from game code the plugin calls under its lock.
    struct OuterAroundFault {
        static constexpr std::string_view name        = "test/OuterAroundFault";
        static inline bool                held_inside = false;
        [[maybe_unused]] static void      operator()(safetyhook::Context &regs) {
            const CallbackScope                                         scope;
            const std::scoped_lock<CallbackMutex<std::recursive_mutex>> lock(g_recursive);
            diagnostics::guarded_callback<FaultHoldingRecursive<0>>(regs);
            held_inside = !free_elsewhere(g_recursive);
        }
        [[maybe_unused]] static void on_fault() { release_after_fault(); }
    };

    // Holds the recursive lock while it runs a callback that faults holding nothing.
    struct OuterAroundLocklessFault {
        static constexpr std::string_view name        = "test/OuterAroundLocklessFault";
        static inline bool                held_inside = false;
        [[maybe_unused]] static void      operator()(safetyhook::Context &regs) {
            const CallbackScope                                         scope;
            const std::scoped_lock<CallbackMutex<std::recursive_mutex>> lock(g_recursive);
            diagnostics::guarded_callback<FaultHoldingNothing<0>>(regs);
            held_inside = !free_elsewhere(g_recursive);
        }
        [[maybe_unused]] static void on_fault() { release_after_fault(); }
    };

    // A fault after a nested callback released its lock normally, holding its own.
    struct FaultAfterNested {
        static constexpr std::string_view name = "test/FaultAfterNested";
        [[maybe_unused]] static void      operator()([[maybe_unused]] safetyhook::Context &regs) {
            const CallbackScope                               scope;
            const std::scoped_lock<CallbackMutex<std::mutex>> lock(g_plain);
            {
                const CallbackScope                                         nested;
                const std::scoped_lock<CallbackMutex<std::recursive_mutex>> again(g_recursive);
            }
            fault();
        }
        [[maybe_unused]] static void on_fault() { release_after_fault(); }
    };
} // namespace

TEST_CASE("a fault releases the plain lock its callback held", "[nfs-rivals][callback-lock]") {
    safetyhook::Context regs {};
    diagnostics::guarded_callback<FaultHoldingPlain>(regs);
    CHECK(free_elsewhere(g_plain));
}

TEST_CASE("a fault releases every level of a recursive lock its callback held",
          "[nfs-rivals][callback-lock]") {
    safetyhook::Context regs {};
    diagnostics::guarded_callback<FaultHoldingRecursive<1>>(regs);
    CHECK(free_elsewhere(g_recursive));
}

TEST_CASE("a nested fault leaves the levels its caller holds", "[nfs-rivals][callback-lock]") {
    safetyhook::Context regs {};
    diagnostics::guarded_callback<OuterAroundFault>(regs);
    CHECK(OuterAroundFault::held_inside);
    CHECK(free_elsewhere(g_recursive));
}

TEST_CASE("a nested fault holding nothing leaves its caller's lock",
          "[nfs-rivals][callback-lock]") {
    safetyhook::Context regs {};
    diagnostics::guarded_callback<OuterAroundLocklessFault>(regs);
    CHECK(OuterAroundLocklessFault::held_inside);
    CHECK(free_elsewhere(g_recursive));
}

TEST_CASE("a fault after a finished nested scope releases only its own lock",
          "[nfs-rivals][callback-lock]") {
    safetyhook::Context regs {};
    diagnostics::guarded_callback<FaultAfterNested>(regs);
    CHECK(free_elsewhere(g_plain));
    CHECK(free_elsewhere(g_recursive));
}

TEST_CASE("a lock taken outside any callback survives a callback's fault",
          "[nfs-rivals][callback-lock]") {
    safetyhook::Context                                         regs {};
    const std::scoped_lock<CallbackMutex<std::recursive_mutex>> lock(g_recursive);
    diagnostics::guarded_callback<FaultHoldingNothing<1>>(regs);
    CHECK_FALSE(free_elsewhere(g_recursive));
}
