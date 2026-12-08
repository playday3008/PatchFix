#include <cstdint>

#include <array>
#include <format>
#include <regex>
#include <string>
#include <string_view>
#include <thread>

#include <Windows.h>

#include <catch2/catch_test_macros.hpp>

#include "core/logger.hpp"

#include "core/arch.hpp"
#include "core/diagnostics/crash_report.hpp"
#include "core/diagnostics/patch_registry.hpp"
#include "core/diagnostics/stack_walker.hpp"

#include "temp_dir.hpp"

namespace patch_registry = diagnostics::patch_registry;

namespace {
    // Runs `log` with the logger writing to a fresh file and returns what it wrote.
    template<typename Log>
    auto logged(const Log &log) -> std::string {
        const test::TempDir dir(L"PatchFix crash report");
        const auto          path = dir.path() / L"crash.log";
        logger::init(path);
        log();
        auto text = test::read_file(path);
        logger::shutdown();
        return text;
    }

    auto crash_line(std::string_view message) -> std::string {
        return std::format("] [crash] [critical] {}\r\n", message);
    }

    void set_pointers(CONTEXT &ctx, std::uintptr_t ip, std::uintptr_t sp, std::uintptr_t fp) {
#ifdef PATCHFIX_ARCH_X86
        ctx.Eip = ip;
        ctx.Esp = sp;
        ctx.Ebp = fp;
#elifdef PATCHFIX_ARCH_X64
        ctx.Rip = ip;
        ctx.Rsp = sp;
        ctx.Rbp = fp;
#elifdef PATCHFIX_ARCH_ARM64
        ctx.Pc = ip;
        ctx.Sp = sp;
        ctx.Fp = fp;
#else
#    error Unsupported architecture
#endif
    }

    void log_fault(EXCEPTION_RECORD rec) {
        CONTEXT ctx {};
        set_pointers(ctx, 0x10, 0x20, 0x30);
        EXCEPTION_POINTERS ep {.ExceptionRecord = &rec, .ContextRecord = &ctx};
        diagnostics::log_crash_report_lightweight(&ep);
    }

    void log_fault(DWORD code, std::uintptr_t address) {
        EXCEPTION_RECORD rec {};
        rec.ExceptionCode    = code;
        rec.ExceptionAddress = reinterpret_cast<void *>(address);
        log_fault(rec);
    }

    // An access violation raised at 0x1234 for an `access` of the data at `address`.
    auto access_violation(ULONG_PTR access, ULONG_PTR address) -> EXCEPTION_RECORD {
        EXCEPTION_RECORD rec {};
        rec.ExceptionCode           = EXCEPTION_ACCESS_VIOLATION;
        rec.ExceptionAddress        = reinterpret_cast<void *>(0x1234);
        rec.NumberParameters        = 2;
        rec.ExceptionInformation[0] = access;
        rec.ExceptionInformation[1] = address;
        return rec;
    }

    void log_report(CONTEXT &ctx, EXCEPTION_RECORD rec) {
        EXCEPTION_POINTERS ep {.ExceptionRecord = &rec, .ContextRecord = &ctx};
        diagnostics::log_crash_report(&ep, "test");
    }

    void log_report(CONTEXT &ctx) {
        EXCEPTION_RECORD rec {};
        rec.ExceptionCode = EXCEPTION_INT_DIVIDE_BY_ZERO;
        log_report(ctx, rec);
    }

    [[gnu::noinline]] void capture_and_log_report() {
        CONTEXT ctx {};
        RtlCaptureContext(&ctx);
        log_report(ctx);
    }

    // Reports from a context captured one call down. x64's RtlCaptureContext gives its caller's
    // context and x86's the one its caller returns to, so this is frame 1 or frame 0.
    [[gnu::noinline]] void log_report_here() {
        capture_and_log_report();
    }

    [[gnu::noinline]] void read(std::uintptr_t addr) {
        static_cast<void>(*reinterpret_cast<const volatile int *>(addr));
    }

    // Reads `addr` under the hook filter; true when the filter handled the fault. The read is a
    // call, as a hook callback is, because clang's __try only covers faults inside calls.
    [[gnu::noinline]] auto read_under_filter(std::uintptr_t addr) -> bool {
        __try {
            read(addr);
        } __except (diagnostics::fault_filter(GetExceptionInformation(), "test")) {
            return true;
        }
        return false;
    }

    // Whether a new thread can take the report gate. It gives the gate back if it took it.
    auto gate_free_on_new_thread() -> bool {
        bool taken = false;
        std::thread([&] -> void {
            diagnostics::ReportGate gate;
            taken = static_cast<bool>(gate);
            gate.end();
        }).join();
        return taken;
    }
} // namespace

TEST_CASE("Lightweight report names the module and offset when there is one", "[crash_report]") {
    const auto address = reinterpret_cast<std::uintptr_t>(&crash_line);
    const auto offset  = address - reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));

    const auto text = logged([&] -> void { log_fault(EXCEPTION_ACCESS_VIOLATION, address); });

    CHECK(text.contains(crash_line(
        std::format("VEH: ACCESS_VIOLATION (0xC0000005) at PatchFix.Tests.exe+0x{:X}", offset))));
}

TEST_CASE("Lightweight report pads the address and pointers to pointer width without a module",
          "[crash_report]") {
#ifdef PATCHFIX_ARCH_X86
    constexpr std::string_view location  = "VEH: INT_DIVIDE_BY_ZERO (0xC0000094) at 0x00001234";
    constexpr std::string_view registers = "VEH: IP=00000010 SP=00000020 FP=00000030";
#elifdef PATCHFIX_ARCH_X64
    constexpr std::string_view location =
        "VEH: INT_DIVIDE_BY_ZERO (0xC0000094) at 0x0000000000001234";
    constexpr std::string_view registers =
        "VEH: IP=0000000000000010 SP=0000000000000020 FP=0000000000000030";
#elifdef PATCHFIX_ARCH_ARM64
    constexpr std::string_view location =
        "VEH: INT_DIVIDE_BY_ZERO (0xC0000094) at 0x0000000000001234";
    constexpr std::string_view registers =
        "VEH: IP=0000000000000010 SP=0000000000000020 FP=0000000000000030";
#else
#    error Unsupported architecture
#endif

    const auto text = logged([] -> void { log_fault(EXCEPTION_INT_DIVIDE_BY_ZERO, 0x1234); });

    const auto at = text.find(crash_line(location));
    REQUIRE(at != std::string::npos);
    CHECK(text.find(crash_line(registers)) > at);
}

TEST_CASE("Lightweight report gives an access violation's kind and data address",
          "[crash_report]") {
#ifdef PATCHFIX_ARCH_X86
    constexpr std::string_view location = "VEH: ACCESS_VIOLATION (0xC0000005) at 0x00001234";
    constexpr std::string_view detail   = "VEH: Access violation: WRITE at address 0x0000DEAD";
#elifdef PATCHFIX_ARCH_X64
    constexpr std::string_view location =
        "VEH: ACCESS_VIOLATION (0xC0000005) at 0x0000000000001234";
    constexpr std::string_view detail =
        "VEH: Access violation: WRITE at address 0x000000000000DEAD";
#elifdef PATCHFIX_ARCH_ARM64
    constexpr std::string_view location =
        "VEH: ACCESS_VIOLATION (0xC0000005) at 0x0000000000001234";
    constexpr std::string_view detail =
        "VEH: Access violation: WRITE at address 0x000000000000DEAD";
#else
#    error Unsupported architecture
#endif

    const auto text = logged([] -> void { log_fault(access_violation(1, 0xDEAD)); });

    const auto at = text.find(crash_line(location));
    REQUIRE(at != std::string::npos);
    const auto detail_at = text.find(crash_line(detail));
    REQUIRE(detail_at != std::string::npos);
    CHECK(detail_at > at);
    CHECK(text.find("] [crash] [critical] VEH: IP=") > detail_at);
}

TEST_CASE("Full report gives an access violation's kind and data address", "[crash_report]") {
#ifdef PATCHFIX_ARCH_X86
    constexpr std::string_view detail = "  Access violation: DEP (execute) at address 0x0000BEEF";
#elifdef PATCHFIX_ARCH_X64
    constexpr std::string_view detail =
        "  Access violation: DEP (execute) at address 0x000000000000BEEF";
#elifdef PATCHFIX_ARCH_ARM64
    constexpr std::string_view detail =
        "  Access violation: DEP (execute) at address 0x000000000000BEEF";
#else
#    error Unsupported architecture
#endif
    diagnostics::init_dbghelp();
    std::array<std::uintptr_t, 8> stack {};
    const auto                    sp = reinterpret_cast<std::uintptr_t>(stack.data());
    CONTEXT                       ctx {};
    set_pointers(ctx, 0x1234, sp, sp);

    const auto text = logged([&] -> void { log_report(ctx, access_violation(8, 0xBEEF)); });

    CHECK(text.contains(crash_line(detail)));
}

TEST_CASE("Full report names a frame's module and offset, and its symbol when there is one",
          "[crash_report]") {
    diagnostics::init_dbghelp();

    const auto text = logged([] -> void { log_report_here(); });

    const std::regex frame(
        R"(\] \[crash\] \[critical\]     #0[01]  PatchFix\.Tests\.exe\+0x[0-9A-F]+)"
        R"(( \((.+) \+0x[0-9A-F]+\))?\r\n)");
    bool found      = false;
    bool symbolized = false;
    bool named      = false;
    for (auto it = std::sregex_iterator(text.begin(), text.end(), frame);
         it != std::sregex_iterator();
         ++it) {
        found = true;
        if ((*it)[1].matched) {
            symbolized = true;
            named      = named || (*it)[2].str().contains("log_report_here");
        }
    }
    REQUIRE(found);
    if (symbolized) {
        CHECK(named);
    }
    CHECK(text.find(crash_line("=== END CRASH REPORT ===")) > text.find("#00"));
}

TEST_CASE("Full report prints a frame outside any module as a padded address", "[crash_report]") {
#ifdef PATCHFIX_ARCH_X86
    constexpr std::string_view frame0 = "    #00  0x00001234";
#elifdef PATCHFIX_ARCH_X64
    constexpr std::string_view frame0 = "    #00  0x0000000000001234";
#elifdef PATCHFIX_ARCH_ARM64
    constexpr std::string_view frame0 = "    #00  0x0000000000001234";
#else
#    error Unsupported architecture
#endif
    diagnostics::init_dbghelp();
    // A zeroed stack, so the walk finds no return address past the first frame.
    std::array<std::uintptr_t, 8> stack {};
    const auto                    sp = reinterpret_cast<std::uintptr_t>(stack.data());
    CONTEXT                       ctx {};
    set_pointers(ctx, 0x1234, sp, sp);

    const auto text = logged([&] -> void { log_report(ctx); });

    CHECK(text.contains(crash_line(frame0)));
}

TEST_CASE("While one thread reports, a fault on another gets the lightweight report",
          "[crash_report]") {
    diagnostics::init_dbghelp();
    std::array<std::uintptr_t, 8> stack {};
    const auto                    sp = reinterpret_cast<std::uintptr_t>(stack.data());
    CONTEXT                       ctx {};
    set_pointers(ctx, 0x1234, sp, sp);
    EXCEPTION_RECORD rec {};
    rec.ExceptionCode    = EXCEPTION_INT_DIVIDE_BY_ZERO;
    rec.ExceptionAddress = reinterpret_cast<void *>(0x1234);
    EXCEPTION_POINTERS ep {.ExceptionRecord = &rec, .ContextRecord = &ctx};

    bool       began       = false;
    int        nested      = 0;
    int        other       = 0;
    bool       other_began = true;
    const auto text        = logged([&] -> void {
        diagnostics::ReportGate gate;
        began = static_cast<bool>(gate);
        if (!gate) {
            return;
        }
        diagnostics::log_crash_report(&ep, "first");
        nested = diagnostics::fault_filter(&ep, "nested");
        std::thread([&] -> void {
            other = diagnostics::fault_filter(&ep, "second");
            diagnostics::ReportGate second;
            other_began = static_cast<bool>(second);
            second.end();
        }).join();
        gate.end();
    });

    REQUIRE(began);
    CHECK(nested == EXCEPTION_CONTINUE_SEARCH);
    CHECK(other == EXCEPTION_EXECUTE_HANDLER);
    CHECK_FALSE(other_began);
    const auto first = text.find("=== CRASH in ");
    REQUIRE(first != std::string::npos);
    CHECK(text.find("=== CRASH in ", first + 1) == std::string::npos);
    CHECK(text.contains(crash_line("=== CRASH in first ===")));
    CHECK(text.contains("] [crash] [critical] VEH: INT_DIVIDE_BY_ZERO (0xC0000094) at 0x"));

    bool released = false;
    std::thread([&] -> void {
        diagnostics::ReportGate gate;
        released = static_cast<bool>(gate);
        gate.end();
    }).join();
    CHECK(released);
}

TEST_CASE("A patch containing the fault is named with its original and current bytes",
          "[crash_report]") {
    const auto                        live = std::to_array<std::uint8_t>({0x90, 0x0A, 0xFF});
    const auto                        base = reinterpret_cast<std::uintptr_t>(live.data());
    const patch_registry::Attribution match {
        .match = patch_registry::Match::contains,
        .entry =
            {
                .base           = base,
                .size           = live.size(),
                .original_bytes = {0x00, 0x0A, 0xFF},
                .original_size  = 3,
                .type           = patch_registry::Type::mid_hook,
                .hook_name      = "FovScale",
            },
    };

    const auto text = logged([&] -> void { diagnostics::log_patch_attribution(match); });

    const auto header   = text.find(crash_line(
        std::format("VEH: >>> Address patched by hook 'FovScale' (mid_hook, 3 bytes at 0x{:X})",
                    base)));
    const auto original = text.find(crash_line("VEH: >>> Original: 00 0A FF"));
    const auto current  = text.find(crash_line("VEH: >>> Current:  90 0A FF"));
    REQUIRE(header != std::string::npos);
    CHECK(original > header);
    CHECK(current > original);
    CHECK(current != std::string::npos);
}

TEST_CASE("A containing patch whose bytes cannot be read says so", "[crash_report]") {
    const patch_registry::Attribution match {
        .match = patch_registry::Match::contains,
        .entry =
            {
                .base           = 0,
                .size           = 2,
                .original_bytes = {0xEB, 0xFE},
                .original_size  = 2,
                .type           = patch_registry::Type::byte_write,
                .hook_name      = "FPSUnlock",
            },
    };

    const auto text = logged([&] -> void { diagnostics::log_patch_attribution(match); });

    CHECK(text.contains(
        crash_line("VEH: >>> Address patched by hook 'FPSUnlock' (byte_write, 2 bytes at 0x0)")));
    CHECK(text.contains(crash_line("VEH: >>> Original: EB FE")));
    CHECK(text.contains(crash_line("VEH: >>> Current:  <unreadable>")));
}

TEST_CASE("A nearby patch is named as a suspect with its distance", "[crash_report]") {
    const patch_registry::Attribution match {
        .match = patch_registry::Match::nearby,
        .entry =
            {
                .base      = 0x1000,
                .size      = 5,
                .type      = patch_registry::Type::byte_write,
                .hook_name = "FPSUnlock",
            },
        .distance = 11,
    };

    const auto text = logged([&] -> void { diagnostics::log_patch_attribution(match); });

    CHECK(text.contains(crash_line(
        "VEH: >>> Suspect: address is 11 bytes from hook 'FPSUnlock' patch site (0x1000, 5 bytes)")));
    CHECK_FALSE(text.contains("Original"));
}

TEST_CASE("A busy registry says attribution was skipped, no match says nothing", "[crash_report]") {
    const auto busy = logged([] -> void {
        diagnostics::log_patch_attribution({.match = patch_registry::Match::busy, .entry = {}});
    });
    CHECK(busy.contains(crash_line("VEH: >>> Patch registry busy, attribution skipped")));

    const auto none = logged([] -> void {
        diagnostics::log_patch_attribution({.match = patch_registry::Match::none, .entry = {}});
    });
    CHECK_FALSE(none.contains("VEH:"));
}

TEST_CASE("A hardware fault the filter handled leaves the report gate free", "[crash_report]") {
    void *reserved = VirtualAlloc(nullptr, 4096, MEM_RESERVE, PAGE_NOACCESS);
    REQUIRE(reserved != nullptr);

    bool       handled = false;
    const auto text    = logged(
        [&] -> void { handled = read_under_filter(reinterpret_cast<std::uintptr_t>(reserved)); });
    VirtualFree(reserved, 0, MEM_RELEASE);

    REQUIRE(handled);
    CHECK(text.contains(crash_line("=== CRASH in test ===")));
    CHECK(gate_free_on_new_thread());
}

// The gate it leaves held cannot be released.
TEST_CASE("A report gate destroyed without end() stays held", "[crash_report][.isolated]") {
    REQUIRE(gate_free_on_new_thread());

    bool took = false;
    std::thread([&] -> void {
        const diagnostics::ReportGate gate;
        took = static_cast<bool>(gate);
    }).join();
    REQUIRE(took);

    CHECK_FALSE(gate_free_on_new_thread());
    const diagnostics::ReportGate here;
    CHECK_FALSE(here);
    CHECK_FALSE(here.reentered());
}
