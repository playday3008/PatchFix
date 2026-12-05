#pragma once

#include <cstdint>

#include <span>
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

    /// What `log_crash_report_lightweight()` reports about one fault.
    struct FaultSummary {
        std::uint32_t  code    = 0; ///< Exception code.
        std::uintptr_t address = 0; ///< Address of the faulting instruction.
        // Spelled out because -Wmissing-designated-field-initializers only skips members that
        // have an initializer.
        // NOLINTNEXTLINE(readability-redundant-member-init)
        std::string_view module_name {};  ///< Module holding `address`, or empty when unknown.
        std::uintptr_t module_offset = 0; ///< `address` minus the module base, used with a module.
        std::uintptr_t ip            = 0; ///< Instruction pointer.
        std::uintptr_t sp            = 0; ///< Stack pointer.
        std::uintptr_t fp            = 0; ///< Frame pointer.
    };

    /// Formats `"VEH: <name> (0x<code>) at <module>+0x<offset>"`, or `at 0x<address>` padded to
    /// pointer width when `fault.module_name` is empty, into `out`. Returns the written prefix of
    /// `out`, cut at its end if the line is longer. Does not allocate.
    [[nodiscard]] auto format_fault_location(std::span<char> out, const FaultSummary &fault)
        -> std::string_view;

    /// Formats `"VEH: IP=<ip> SP=<sp> FP=<fp>"`, each padded to pointer width, into `out`. Returns
    /// the written prefix of `out`, cut at its end if the line is longer. Does not allocate.
    [[nodiscard]] auto format_fault_registers(std::span<char> out, const FaultSummary &fault)
        -> std::string_view;

    /// Logs the exception code, its address as module+offset where known, and the instruction,
    /// stack and frame pointers, through `logger::crash()`. No stack walk, no dbghelp, no heap and
    /// no `spdlog` lock, so it works while the heap is corrupt. Looking up the module
    /// takes the loader lock.
    void log_crash_report_lightweight(EXCEPTION_POINTERS *ep);

    /// Formats `bytes` as uppercase hex pairs separated by spaces into `out`. Returns the written
    /// prefix of `out`, cut at its end if the text is longer. Does not allocate.
    [[nodiscard]] auto format_hex(std::span<char> out, std::span<const std::uint8_t> bytes)
        -> std::string_view;

    /// Formats the line naming the patch `match` found for the fault at `ip` into `out`: the hook
    /// whose patch contains it, a patch nearby as a suspect with its distance, or that the
    /// registry was busy. Empty for `Match::none`. Returns the written prefix of `out`, cut at its
    /// end if the line is longer. Does not allocate.
    [[nodiscard]] auto format_patch_match(std::span<char>                    out,
                                          const patch_registry::Attribution &match,
                                          std::uintptr_t ip) -> std::string_view;

    /// Logs the line from `format_patch_match()`, and for a containing patch its original and
    /// current bytes, through `logger::crash()`. No heap and no `spdlog` lock. Logs nothing for
    /// `Match::none`.
    void log_patch_attribution(const patch_registry::Attribution &match, std::uintptr_t ip);
} // namespace diagnostics
