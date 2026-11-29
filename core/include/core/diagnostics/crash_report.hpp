#pragma once

#include <cstdint>

#include <string_view>

#include <Windows.h>

namespace diagnostics {
    /// Instruction pointer of a CONTEXT.
    [[nodiscard]] auto context_ip(const CONTEXT *ctx) -> std::uintptr_t;
    /// Stack pointer of a CONTEXT.
    [[nodiscard]] auto context_sp(const CONTEXT *ctx) -> std::uintptr_t;
    /// Frame pointer of a CONTEXT.
    [[nodiscard]] auto context_fp(const CONTEXT *ctx) -> std::uintptr_t;

    /// Name of a hardware exception code without the `EXCEPTION_` prefix, such as
    /// `"ACCESS_VIOLATION"`, or `"UNKNOWN"` for any other code.
    auto exception_code_name(std::uint32_t code) -> std::string_view;

    /// Whether `exception_code_name()` knows `code`. False for any other code, such as a C++
    /// `throw`.
    auto is_hardware_exception(std::uint32_t code) -> bool;

    /// `__except` filter for hook code. For a hardware exception other than stack overflow, writes
    /// the full crash report naming `hook_name` and a minidump, then returns
    /// `EXCEPTION_EXECUTE_HANDLER`. Anything else, or a fault raised while this thread is already
    /// reporting, returns `EXCEPTION_CONTINUE_SEARCH`.
    [[nodiscard]] auto fault_filter(EXCEPTION_POINTERS *ep, std::string_view hook_name) -> int;

    /// Logs the exception, access-violation detail, general registers and a symbolized stack trace
    /// under a header naming `context_name`, then flushes the crash log. Allocates; symbols need
    /// `init_dbghelp()` to have run.
    void log_crash_report(EXCEPTION_POINTERS *ep, std::string_view context_name);

    /// Logs the exception code, its address as module+offset where known, and the
    /// instruction, stack and frame pointers. No stack walk and no dbghelp, but it still allocates.
    void log_crash_report_lightweight(EXCEPTION_POINTERS *ep);

    /// Logs the hook whose patch contains the faulting instruction, with the patch's original and
    /// current bytes, or else names a patch within 64 bytes as a suspect. Logs nothing when neither
    /// applies.
    void log_patch_attribution(EXCEPTION_POINTERS *ep);
} // namespace diagnostics
