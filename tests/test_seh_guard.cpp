#include <cstdint>

#include <string_view>

#include <Windows.h>

#include <catch2/catch_test_macros.hpp>

#include <safetyhook/context.hpp>

#include "core/arch.hpp"
#include "core/diagnostics/seh_guard.hpp"

namespace {
    int g_calls   = 0;
    int g_replays = 0;

    // Stands in for the erased instruction: `mov rcx, 42` (`ecx` on x86).
    void replay_mov(safetyhook::Context &regs) {
        ++g_replays;
#ifdef PATCHFIX_ARCH_X86
        regs.ecx = 42;
#elifdef PATCHFIX_ARCH_X64
        regs.rcx = 42;
#elifdef PATCHFIX_ARCH_ARM64
        static_assert(false, "safetyhook::Context has no ARM64 layout");
#else
#    error Unsupported architecture
#endif
    }

    void clobber_and_fault(safetyhook::Context &regs) {
        ++g_calls;
#ifdef PATCHFIX_ARCH_X86
        regs.eax = 7;
#elifdef PATCHFIX_ARCH_X64
        regs.rax = 7;
#elifdef PATCHFIX_ARCH_ARM64
        static_assert(false, "safetyhook::Context has no ARM64 layout");
#else
#    error Unsupported architecture
#endif
        RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
    }

    struct FaultingReplay {
        static constexpr std::string_view name = "test/FaultingReplay";
        [[maybe_unused]] static void      operator()(safetyhook::Context &regs) {
            clobber_and_fault(regs);
        }
        [[maybe_unused]] static void replay(safetyhook::Context &regs) { replay_mov(regs); }
    };

    struct FaultingPlain {
        static constexpr std::string_view name = "test/FaultingPlain";
        [[maybe_unused]] static void      operator()(safetyhook::Context &regs) {
            clobber_and_fault(regs);
        }
    };

    int g_faults = 0;
    int g_sum    = 0;

    struct FaultingCleanup {
        static constexpr std::string_view name = "test/FaultingCleanup";
        [[maybe_unused]] static void      operator()(safetyhook::Context &regs) {
            clobber_and_fault(regs);
        }
        [[maybe_unused]] static void on_fault() { ++g_faults; }
    };

    struct FaultingReplayCleanup {
        static constexpr std::string_view name = "test/FaultingReplayCleanup";
        [[maybe_unused]] static void      operator()(safetyhook::Context &regs) {
            clobber_and_fault(regs);
        }
        [[maybe_unused]] static void replay(safetyhook::Context &regs) { replay_mov(regs); }
        [[maybe_unused]] static void on_fault() { ++g_faults; }
    };

    struct PassingCleanup {
        static constexpr std::string_view name = "test/PassingCleanup";
        [[maybe_unused]] static void      operator()([[maybe_unused]] safetyhook::Context &regs) {
            ++g_calls;
        }
        [[maybe_unused]] static void on_fault() { ++g_faults; }
    };

    struct CallSum {
        static constexpr std::string_view name = "test/CallSum";
        static void                       operator()(int a, int b) { g_sum += a + b; }
    };

    struct CallFaulting {
        static constexpr std::string_view name = "test/CallFaulting";
        static void                       operator()([[maybe_unused]] int value) {
            ++g_calls;
            RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
        }
        static void on_fault() { ++g_faults; }
    };

    struct CallFaultingPlain {
        static constexpr std::string_view name = "test/CallFaultingPlain";
        static void                       operator()() {
            ++g_calls;
            RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
        }
    };

    struct CallFaultingAny {
        static constexpr std::string_view name = "test/CallFaultingAny";
        template<typename T>
        static void operator()([[maybe_unused]] T value) {
            ++g_calls;
            RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
        }
        static void on_fault() { ++g_faults; }
    };

    auto acc(const safetyhook::Context &regs) -> std::uintptr_t {
#ifdef PATCHFIX_ARCH_X86
        return regs.eax;
#elifdef PATCHFIX_ARCH_X64
        return regs.rax;
#elifdef PATCHFIX_ARCH_ARM64
        static_assert(false, "safetyhook::Context has no ARM64 layout");
#else
#    error Unsupported architecture
#endif
    }

    auto counter(const safetyhook::Context &regs) -> std::uintptr_t {
#ifdef PATCHFIX_ARCH_X86
        return regs.ecx;
#elifdef PATCHFIX_ARCH_X64
        return regs.rcx;
#elifdef PATCHFIX_ARCH_ARM64
        static_assert(false, "safetyhook::Context has no ARM64 layout");
#else
#    error Unsupported architecture
#endif
    }
} // namespace

TEST_CASE("a faulting replaying callback replays on its entry registers from then on",
          "[seh_guard]") {
    g_calls = g_replays = 0;
    safetyhook::Context regs {};

    diagnostics::guarded_callback<FaultingReplay>(regs);

    CHECK(g_calls == 1);
    CHECK(g_replays == 1);
    CHECK(acc(regs) == 0);
    CHECK(counter(regs) == 42);

    safetyhook::Context next {};
    diagnostics::guarded_callback<FaultingReplay>(next);

    CHECK(g_calls == 1);
    CHECK(g_replays == 2);
    CHECK(counter(next) == 42);
}

TEST_CASE("a faulting plain callback is skipped from then on", "[seh_guard]") {
    g_calls = g_replays = 0;
    safetyhook::Context regs {};

    diagnostics::guarded_callback<FaultingPlain>(regs);
    diagnostics::guarded_callback<FaultingPlain>(regs);

    CHECK(g_calls == 1);
    CHECK(g_replays == 0);
}

TEST_CASE("a faulting callback's on_fault runs once and the callback is skipped after",
          "[seh_guard]") {
    g_calls = g_replays = g_faults = 0;
    safetyhook::Context regs {};

    diagnostics::guarded_callback<FaultingCleanup>(regs);
    diagnostics::guarded_callback<FaultingCleanup>(regs);

    CHECK(g_calls == 1);
    CHECK(g_faults == 1);
    CHECK(g_replays == 0);
}

TEST_CASE("a faulting replaying callback cleans up once and keeps replaying", "[seh_guard]") {
    g_calls = g_replays = g_faults = 0;
    safetyhook::Context regs {};

    diagnostics::guarded_callback<FaultingReplayCleanup>(regs);
    diagnostics::guarded_callback<FaultingReplayCleanup>(regs);

    CHECK(g_calls == 1);
    CHECK(g_faults == 1);
    CHECK(g_replays == 2);
    CHECK(counter(regs) == 42);
}

TEST_CASE("a callback that does not fault never cleans up", "[seh_guard]") {
    g_calls = g_replays = g_faults = 0;
    safetyhook::Context regs {};

    diagnostics::guarded_callback<PassingCleanup>(regs);
    diagnostics::guarded_callback<PassingCleanup>(regs);

    CHECK(g_calls == 2);
    CHECK(g_faults == 0);
}

TEST_CASE("a guarded call runs its arguments through and reports that it ran", "[seh_guard]") {
    g_sum = 0;

    CHECK(diagnostics::guarded_call<CallSum>(2, 3));
    CHECK(diagnostics::guarded_call<CallSum>(4, 5));

    CHECK(g_sum == 14);
}

TEST_CASE("a faulting guarded call cleans up once and is skipped from then on", "[seh_guard]") {
    g_calls = g_faults = 0;

    CHECK_FALSE(diagnostics::guarded_call<CallFaulting>(1));
    CHECK_FALSE(diagnostics::guarded_call<CallFaulting>(1));

    CHECK(g_calls == 1);
    CHECK(g_faults == 1);
}

TEST_CASE("a faulting guarded call without on_fault is skipped from then on", "[seh_guard]") {
    g_calls = 0;

    CHECK_FALSE(diagnostics::guarded_call<CallFaultingPlain>());
    CHECK_FALSE(diagnostics::guarded_call<CallFaultingPlain>());

    CHECK(g_calls == 1);
}

TEST_CASE("guarded_call shares one fault flag across argument types", "[seh_guard]") {
    g_calls = g_faults = 0;

    CHECK_FALSE(diagnostics::guarded_call<CallFaultingAny>(1));
    CHECK_FALSE(diagnostics::guarded_call<CallFaultingAny>(1.0));

    CHECK(g_calls == 1);
    CHECK(g_faults == 1);
}
