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

    /// Process-wide gate that lets one thread at a time write a full crash report and minidump.
    /// Construction takes the gate if it is free; only `end()` releases it. When the gate is held,
    /// the caller falls back to `log_crash_report_lightweight()`. No heap and no lock. Destruction
    /// does not release the gate: a fault inside the report that a frame above catches unwinds
    /// this object, and the gate must then stay held so later reports keep off the heap the
    /// first one may have broken. While the process is exiting the gate is never taken: the
    /// other threads are gone by then, and a lock one of them held, in dbghelp or the heap,
    /// would hang the full report and the exit with it.
    class ReportGate {
      public:
        ReportGate() noexcept;
        ~ReportGate()                                      = default;
        ReportGate(const ReportGate &)                     = delete;
        ReportGate(ReportGate &&)                          = delete;
        auto operator=(const ReportGate &) -> ReportGate & = delete;
        auto operator=(ReportGate &&) -> ReportGate &      = delete;

        /// Whether this object holds the gate: it took it and has not called `end()`.
        [[nodiscard]] explicit operator bool() const noexcept { return m_held; }

        /// Whether this thread already held the gate, so this is a fault raised while reporting.
        [[nodiscard]] auto reentered() const noexcept -> bool;

        /// Releases the gate if this object holds it, once the report is complete. Later calls do
        /// nothing, so they cannot release a gate another thread has taken since.
        void end() noexcept;

      private:
        DWORD m_holder = 0; ///< Thread that held the gate before, or 0 when this object took it.
        bool  m_held   = false; ///< Whether this object holds the gate.
    };

    /// `__except` filter for hook code. For a hardware exception other than stack overflow, writes
    /// the full crash report naming `hook_name` and a minidump, then returns
    /// `EXCEPTION_EXECUTE_HANDLER`. While another thread holds the report gate it writes the
    /// lightweight report instead, and still returns `EXCEPTION_EXECUTE_HANDLER`. Anything else, or
    /// a fault raised while this thread holds the gate, returns `EXCEPTION_CONTINUE_SEARCH`.
    [[nodiscard]] auto fault_filter(EXCEPTION_POINTERS *ep, std::string_view hook_name) -> int;

    /// Logs the exception, access-violation detail, general registers and a symbolized stack trace
    /// under a header naming `context_name`, through `logger::crash()`. Only dbghelp allocates,
    /// for symbols and for the x86 stack walk, and a fault in it costs those, not the report.
    /// Symbols need `init_dbghelp()` to have run.
    void log_crash_report(EXCEPTION_POINTERS *ep, std::string_view context_name);

    /// Logs the exception code, its address as module+offset where known, the access kind and data
    /// address of an access violation, and the instruction, stack and frame pointers, through
    /// `logger::crash()`. No stack walk, no dbghelp, no heap and no `spdlog` lock, so it works
    /// while the heap is corrupt. Looking up the module takes the loader lock.
    void log_crash_report_lightweight(EXCEPTION_POINTERS *ep);

    /// Logs the line naming the patch `match` found: the hook whose patch contains the fault, with
    /// that patch's original and current bytes, a patch nearby as a suspect with
    /// `Attribution::distance`, or that the registry was busy. Logs nothing for `Match::none`. Goes
    /// through `logger::crash()`, so no heap and no `spdlog` lock.
    void log_patch_attribution(const patch_registry::Attribution &match);
} // namespace diagnostics
