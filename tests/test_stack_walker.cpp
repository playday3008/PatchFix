#include <cstddef>

#include <array>
#include <span>

#include <Windows.h>

#include <catch2/catch_test_macros.hpp>

#include "core/arch.hpp"
#include "core/diagnostics/stack_walker.hpp"

// Every test calls init_dbghelp() first, as the plugin does at startup: ctest
// runs each test case in its own process.
namespace {
    // Walks from a faulting CONTEXT, as the crash handler does. The filter runs
    // before unwinding, so the raising frames are still on the stack.
    std::span<diagnostics::StackFrame> g_buf;
    std::size_t                        g_captured = 0;

    auto filter(EXCEPTION_POINTERS *ep) -> int {
        g_captured = diagnostics::capture_stack(ep->ContextRecord, g_buf).size();
        return EXCEPTION_EXECUTE_HANDLER;
    }

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wlanguage-extension-token"
    [[gnu::noinline]] void raise_and_capture() {
        __try {
            RaiseException(0xE0000001, 0, 0, nullptr);
        } __except (filter(GetExceptionInformation())) {
        }
    }
#pragma clang diagnostic pop

    // Two more real frames between the raise and the test body.
    volatile int g_sink = 0;

    [[gnu::noinline]] void level2() {
        raise_and_capture();
        g_sink = g_sink + 1;
    }

    [[gnu::noinline]] void level1() {
        level2();
        g_sink = g_sink + 1;
    }

    auto capture_into(std::span<diagnostics::StackFrame> buf) -> std::size_t {
        g_buf      = buf;
        g_captured = 0;
        level1();
        return g_captured;
    }

    // Faults without a prologue of its own, so x64 emits no unwind entry for
    // it and the walk has to recover the caller from the top of the stack.
    [[gnu::noinline]] auto leaf_read(const volatile int *p) -> int {
        return *p;
    }

    // Read through a volatile so the compiler cannot see the null and fold the
    // faulting load away.
    const volatile int *volatile g_bad_ptr = nullptr;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wlanguage-extension-token"
    [[gnu::noinline]] void fault_in_leaf() {
        __try {
            g_sink = leaf_read(g_bad_ptr);
        } __except (filter(GetExceptionInformation())) {
        }
    }
#pragma clang diagnostic pop

    // A call through a null function pointer faults with the program counter at
    // 0. The walk must still record that frame and reach the caller.
    using NullFn              = void (*)();
    volatile NullFn g_null_fn = nullptr;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wlanguage-extension-token"
    [[gnu::noinline]] void fault_on_null_call() {
        __try {
            g_null_fn();
        } __except (filter(GetExceptionInformation())) {
        }
    }

    // Walks a fault context whose stack pointer is garbage, as after a stack
    // smash. The walk must not fault itself; one frame is all it can trust.
    std::size_t g_corrupt_captured     = 0;
    bool        g_corrupt_walk_faulted = false;

    auto corrupt_filter(EXCEPTION_POINTERS *ep) -> int {
        CONTEXT ctx = *ep->ContextRecord;
#ifdef PATCHFIX_ARCH_X86
        ctx.Esp = 0x10;
        ctx.Ebp = 0x10;
#elifdef PATCHFIX_ARCH_X64
        ctx.Rsp = 0x10;
        ctx.Rbp = 0x10;
#elifdef PATCHFIX_ARCH_ARM64
        ctx.Sp = 0x10;
        ctx.Fp = 0x10;
#else
#    error Unsupported architecture
#endif
        __try {
            g_corrupt_captured = diagnostics::capture_stack(&ctx, g_buf).size();
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            g_corrupt_walk_faulted = true;
        }
        return EXCEPTION_EXECUTE_HANDLER;
    }

    [[gnu::noinline]] void walk_corrupt_stack() {
        __try {
            RaiseException(0xE0000002, 0, 0, nullptr);
        } __except (corrupt_filter(GetExceptionInformation())) {
        }
    }
#pragma clang diagnostic pop
} // namespace

TEST_CASE("capture_stack walks past the faulting frame", "[stack_walker]") {
    diagnostics::init_dbghelp();
    std::array<diagnostics::StackFrame, diagnostics::k_max_frames> buf {};
    auto                                                           n = capture_into(buf);

    REQUIRE(n >= 4);
    for (std::size_t i = 0; i < n; ++i) {
        CHECK(buf.at(i).address != 0);
    }
}

TEST_CASE("capture_stack stops at the buffer size", "[stack_walker]") {
    diagnostics::init_dbghelp();
    std::array<diagnostics::StackFrame, 2> buf {};

    CHECK(capture_into(buf) == 2);
}

TEST_CASE("capture_stack walks out of a leaf function", "[stack_walker]") {
    diagnostics::init_dbghelp();
    std::array<diagnostics::StackFrame, diagnostics::k_max_frames> buf {};
    g_buf      = buf;
    g_captured = 0;
    fault_in_leaf();

    // The leaf, fault_in_leaf, and at least this test body above them.
    REQUIRE(g_captured >= 3);
}

TEST_CASE("capture_stack walks out of a call through null", "[stack_walker]") {
    diagnostics::init_dbghelp();
    std::array<diagnostics::StackFrame, diagnostics::k_max_frames> buf {};
    g_buf      = buf;
    g_captured = 0;
    fault_on_null_call();

    // The null frame itself, fault_on_null_call, and this test body above it.
    REQUIRE(g_captured >= 3);
    CHECK(buf.at(0).address == 0);
    CHECK(buf.at(1).address != 0);
}

TEST_CASE("capture_stack survives a corrupt stack pointer", "[stack_walker]") {
    diagnostics::init_dbghelp();
    std::array<diagnostics::StackFrame, diagnostics::k_max_frames> buf {};
    g_buf                  = buf;
    g_corrupt_captured     = 0;
    g_corrupt_walk_faulted = false;
    walk_corrupt_stack();

    CHECK_FALSE(g_corrupt_walk_faulted);
    CHECK(g_corrupt_captured >= 1);
}
