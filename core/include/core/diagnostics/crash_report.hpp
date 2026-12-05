#pragma once

#include <cstdint>

#include <string_view>

#include <Windows.h>

#include "core/diagnostics/patch_registry.hpp"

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
    /// under a header naming `context_name`, through `logger::crash()`. Only dbghelp allocates,
    /// for symbols and for the x86 stack walk, and a fault in it costs those, not the report.
    /// Symbols need `init_dbghelp()` to have run.
    void log_crash_report(EXCEPTION_POINTERS *ep, std::string_view context_name);

    /// Logs the exception code, its address as module+offset where known, and the instruction,
    /// stack and frame pointers, through `logger::crash()`. No stack walk, no dbghelp, no heap and
    /// no `spdlog` lock, so it works while the heap is corrupt. Looking up the module
    /// takes the loader lock.
    void log_crash_report_lightweight(EXCEPTION_POINTERS *ep);

    /// Logs the line naming the patch `match` found for the fault at `ip`: the hook whose patch
    /// contains it, with that patch's original and current bytes, a patch nearby as a suspect with
    /// its distance, or that the registry was busy. Logs nothing for `Match::none`. Goes through
    /// `logger::crash()`, so no heap and no `spdlog` lock.
    void log_patch_attribution(const patch_registry::Attribution &match, std::uintptr_t ip);
} // namespace diagnostics
