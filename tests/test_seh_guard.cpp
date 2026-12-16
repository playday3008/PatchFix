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
        static void operator()(safetyhook::Context &regs) { clobber_and_fault(regs); }
        static void replay(safetyhook::Context &regs) { replay_mov(regs); }
    };

    struct FaultingPlain {
        static constexpr std::string_view name = "test/FaultingPlain";
        static void operator()(safetyhook::Context &regs) { clobber_and_fault(regs); }
    };

    int g_faults = 0;

    struct FaultingCleanup {
        static constexpr std::string_view name = "test/FaultingCleanup";
        static void operator()(safetyhook::Context &regs) { clobber_and_fault(regs); }
        static void on_fault() { ++g_faults; }
    };

    struct FaultingReplayCleanup {
        static constexpr std::string_view name = "test/FaultingReplayCleanup";
        static void operator()(safetyhook::Context &regs) { clobber_and_fault(regs); }
        static void replay(safetyhook::Context &regs) { replay_mov(regs); }
        static void on_fault() { ++g_faults; }
    };

    struct PassingCleanup {
        static constexpr std::string_view name = "test/PassingCleanup";
        static void                       operator()(safetyhook::Context                       &/*regs*/) { ++g_calls; }
        static void                       on_fault() { ++g_faults; }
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
