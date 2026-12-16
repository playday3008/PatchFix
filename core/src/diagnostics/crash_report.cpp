#include "core/diagnostics/crash_report.hpp"

#include <cstddef>
#include <cstdint>

#include <array>
#include <atomic>
#include <ranges>
#include <span>
#include <string_view>

#include <Windows.h>

#include "core/logger.hpp"

#include "core/arch.hpp"
#include "core/diagnostics/minidump.hpp"
#include "core/diagnostics/patch_registry.hpp"
#include "core/diagnostics/stack_walker.hpp"
#include "core/util/format.hpp"
#include "core/win32/module.hpp"

namespace diagnostics {
    namespace {
        // Hex digits of an address on this architecture, as a {:0{}X} width.
        constexpr int k_addr_digits = sizeof(std::uintptr_t) * 2;
    } // namespace

    auto context_ip(const CONTEXT *ctx) -> std::uintptr_t {
#ifdef PATCHFIX_ARCH_X86
        return static_cast<std::uintptr_t>(ctx->Eip);
#elifdef PATCHFIX_ARCH_X64
        return static_cast<std::uintptr_t>(ctx->Rip);
#elifdef PATCHFIX_ARCH_ARM64
        return static_cast<std::uintptr_t>(ctx->Pc);
#else
#    error Unsupported architecture
#endif
    }

    auto context_sp(const CONTEXT *ctx) -> std::uintptr_t {
#ifdef PATCHFIX_ARCH_X86
        return static_cast<std::uintptr_t>(ctx->Esp);
#elifdef PATCHFIX_ARCH_X64
        return static_cast<std::uintptr_t>(ctx->Rsp);
#elifdef PATCHFIX_ARCH_ARM64
        return static_cast<std::uintptr_t>(ctx->Sp);
#else
#    error Unsupported architecture
#endif
    }

    auto context_fp(const CONTEXT *ctx) -> std::uintptr_t {
#ifdef PATCHFIX_ARCH_X86
        return static_cast<std::uintptr_t>(ctx->Ebp);
#elifdef PATCHFIX_ARCH_X64
        return static_cast<std::uintptr_t>(ctx->Rbp);
#elifdef PATCHFIX_ARCH_ARM64
        return static_cast<std::uintptr_t>(ctx->Fp);
#else
#    error Unsupported architecture
#endif
    }

    namespace {
        // Logs the access kind and data address of an access violation on one line led by
        // `prefix`. Logs nothing for any other exception.
        void log_access_violation_detail(const EXCEPTION_RECORD *rec, std::string_view prefix) {
            if (rec->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || rec->NumberParameters < 2) {
                return;
            }
            auto access_type = rec->ExceptionInformation[0];
            auto fault_addr  = rec->ExceptionInformation[1];

            std::string_view type_str;
            if (access_type == 0) {
                type_str = "READ";
            } else if (access_type == 1) {
                type_str = "WRITE";
            } else if (access_type == 8) {
                type_str = "DEP (execute)";
            } else {
                type_str = "UNKNOWN";
            }

            logger::crash().critical("{}Access violation: {} at address 0x{:0{}X}",
                                     prefix,
                                     type_str,
                                     fault_addr,
                                     k_addr_digits);
        }

        void log_registers(const CONTEXT *ctx) {
#ifdef PATCHFIX_ARCH_X86
            logger::crash().critical("  EAX={:08X}  EBX={:08X}  ECX={:08X}  EDX={:08X}",
                                     ctx->Eax,
                                     ctx->Ebx,
                                     ctx->Ecx,
                                     ctx->Edx);
            logger::crash().critical("  ESI={:08X}  EDI={:08X}  EBP={:08X}  ESP={:08X}",
                                     ctx->Esi,
                                     ctx->Edi,
                                     ctx->Ebp,
                                     ctx->Esp);
            logger::crash().critical("  EIP={:08X}  EFLAGS={:08X}", ctx->Eip, ctx->EFlags);
#elifdef PATCHFIX_ARCH_X64
            logger::crash().critical("  RAX={:016X}  RBX={:016X}  RCX={:016X}  RDX={:016X}",
                                     ctx->Rax,
                                     ctx->Rbx,
                                     ctx->Rcx,
                                     ctx->Rdx);
            logger::crash().critical("  RSI={:016X}  RDI={:016X}  RBP={:016X}  RSP={:016X}",
                                     ctx->Rsi,
                                     ctx->Rdi,
                                     ctx->Rbp,
                                     ctx->Rsp);
            logger::crash().critical("  R8 ={:016X}  R9 ={:016X}  R10={:016X}  R11={:016X}",
                                     ctx->R8,
                                     ctx->R9,
                                     ctx->R10,
                                     ctx->R11);
            logger::crash().critical("  R12={:016X}  R13={:016X}  R14={:016X}  R15={:016X}",
                                     ctx->R12,
                                     ctx->R13,
                                     ctx->R14,
                                     ctx->R15);
            logger::crash().critical("  RIP={:016X}  RFLAGS={:016X}", ctx->Rip, ctx->EFlags);
#elifdef PATCHFIX_ARCH_ARM64
            logger::crash().critical("  X0 ={:016X}  X1 ={:016X}  X2 ={:016X}  X3 ={:016X}",
                                     ctx->X0,
                                     ctx->X1,
                                     ctx->X2,
                                     ctx->X3);
            logger::crash().critical("  X4 ={:016X}  X5 ={:016X}  X6 ={:016X}  X7 ={:016X}",
                                     ctx->X4,
                                     ctx->X5,
                                     ctx->X6,
                                     ctx->X7);
            logger::crash().critical("  X8 ={:016X}  X9 ={:016X}  X10={:016X}  X11={:016X}",
                                     ctx->X8,
                                     ctx->X9,
                                     ctx->X10,
                                     ctx->X11);
            logger::crash().critical("  X12={:016X}  X13={:016X}  X14={:016X}  X15={:016X}",
                                     ctx->X12,
                                     ctx->X13,
                                     ctx->X14,
                                     ctx->X15);
            logger::crash().critical("  X16={:016X}  X17={:016X}  X18={:016X}  X19={:016X}",
                                     ctx->X16,
                                     ctx->X17,
                                     ctx->X18,
                                     ctx->X19);
            logger::crash().critical("  X20={:016X}  X21={:016X}  X22={:016X}  X23={:016X}",
                                     ctx->X20,
                                     ctx->X21,
                                     ctx->X22,
                                     ctx->X23);
            logger::crash().critical("  X24={:016X}  X25={:016X}  X26={:016X}  X27={:016X}",
                                     ctx->X24,
                                     ctx->X25,
                                     ctx->X26,
                                     ctx->X27);
            logger::crash().critical("  X28={:016X}  FP ={:016X}  LR ={:016X}  SP ={:016X}",
                                     ctx->X28,
                                     ctx->Fp,
                                     ctx->Lr,
                                     ctx->Sp);
            logger::crash().critical("  PC ={:016X}  CPSR={:08X}", ctx->Pc, ctx->Cpsr);
#else
#    error Unsupported architecture
#endif
        }

        void log_frame(std::size_t index, const StackFrame &frame) {
            if (frame.module.empty()) {
                logger::crash().critical("    #{:02d}  0x{:0{}X}",
                                         index,
                                         frame.address,
                                         k_addr_digits);
            } else if (frame.symbol.empty()) {
                logger::crash().critical("    #{:02d}  {}+0x{:X}",
                                         index,
                                         frame.module,
                                         frame.module_offset);
            } else {
                logger::crash().critical("    #{:02d}  {}+0x{:X} ({} +0x{:X})",
                                         index,
                                         frame.module,
                                         frame.module_offset,
                                         frame.symbol,
                                         frame.symbol_offset);
            }
        }

        // Id of the thread writing a full report, or 0. Thread ids are never 0. One report at a
        // time keeps the lines of each report together in the log and keeps the minidump's
        // dbghelp calls off the stack walker's.
        std::atomic<DWORD> g_reporter {0};

        auto fault_filter_impl(EXCEPTION_POINTERS *ep, std::string_view context) -> int {
            auto code = static_cast<std::uint32_t>(ep->ExceptionRecord->ExceptionCode);
            if (!is_hardware_exception(code) || code == EXCEPTION_STACK_OVERFLOW) {
                return EXCEPTION_CONTINUE_SEARCH;
            }

            ReportGate gate;
            // Symbol lookup and the minidump still allocate, and the report takes the loader
            // lock. If the original fault happened inside the allocator or under the loader lock,
            // doing that again on the same thread deadlocks or double-faults, and the report that
            // would have explained the crash never appears.
            if (gate.reentered()) {
                return EXCEPTION_CONTINUE_SEARCH;
            }
            if (!gate) {
                log_crash_report_lightweight(ep);
                return EXCEPTION_EXECUTE_HANDLER;
            }

            log_crash_report(ep, context);
            minidump::write(ep);
            gate.end();

            return EXCEPTION_EXECUTE_HANDLER;
        }
    } // namespace

    auto exception_code_name(std::uint32_t code) -> std::string_view {
        switch (code) {
            case EXCEPTION_ACCESS_VIOLATION:
                return "ACCESS_VIOLATION";
            case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
                return "ARRAY_BOUNDS_EXCEEDED";
            case EXCEPTION_DATATYPE_MISALIGNMENT:
                return "DATATYPE_MISALIGNMENT";
            case EXCEPTION_FLT_DENORMAL_OPERAND:
                return "FLT_DENORMAL_OPERAND";
            case EXCEPTION_FLT_DIVIDE_BY_ZERO:
                return "FLT_DIVIDE_BY_ZERO";
            case EXCEPTION_FLT_INEXACT_RESULT:
                return "FLT_INEXACT_RESULT";
            case EXCEPTION_FLT_INVALID_OPERATION:
                return "FLT_INVALID_OPERATION";
            case EXCEPTION_FLT_OVERFLOW:
                return "FLT_OVERFLOW";
            case EXCEPTION_FLT_STACK_CHECK:
                return "FLT_STACK_CHECK";
            case EXCEPTION_FLT_UNDERFLOW:
                return "FLT_UNDERFLOW";
            case EXCEPTION_ILLEGAL_INSTRUCTION:
                return "ILLEGAL_INSTRUCTION";
            case EXCEPTION_IN_PAGE_ERROR:
                return "IN_PAGE_ERROR";
            case EXCEPTION_INT_DIVIDE_BY_ZERO:
                return "INT_DIVIDE_BY_ZERO";
            case EXCEPTION_INT_OVERFLOW:
                return "INT_OVERFLOW";
            case EXCEPTION_PRIV_INSTRUCTION:
                return "PRIV_INSTRUCTION";
            case EXCEPTION_STACK_OVERFLOW:
                return "STACK_OVERFLOW";
            default:
                return "UNKNOWN";
        }
    }

    auto is_hardware_exception(std::uint32_t code) -> bool {
        return exception_code_name(code) != "UNKNOWN";
    }

    void log_crash_report(EXCEPTION_POINTERS *ep, std::string_view context_name) {
        auto      *rec       = ep->ExceptionRecord;
        auto       code      = static_cast<std::uint32_t>(rec->ExceptionCode);
        const auto crash_log = logger::crash();

        crash_log.critical("=== CRASH in {} ===", context_name);
        crash_log.critical("  Exception: {} (0x{:08X}) at 0x{:0{}X}",
                           exception_code_name(code),
                           code,
                           reinterpret_cast<std::uintptr_t>(rec->ExceptionAddress),
                           k_addr_digits);
        log_access_violation_detail(rec, "  ");

        log_registers(ep->ContextRecord);

        std::array<std::uintptr_t, k_max_frames> buf {};
        const auto                               frames = capture_stack(ep->ContextRecord, buf);
        crash_log.critical("  Stack trace ({} frames):", frames.size());
        resolve_frames(frames, log_frame);

        crash_log.critical("=== END CRASH REPORT ===");
    }

    void log_crash_report_lightweight(EXCEPTION_POINTERS *ep) {
        const auto *rec     = ep->ExceptionRecord;
        const auto *ctx     = ep->ContextRecord;
        const auto  code    = static_cast<std::uint32_t>(rec->ExceptionCode);
        const auto  address = reinterpret_cast<std::uintptr_t>(rec->ExceptionAddress);

        // The fault address is frame 0 of a stack, so it resolves like one.
        std::array<char, k_max_module_name_len> name {};
        const auto                              frame = resolve_module(address, name);

        if (frame.module.empty()) {
            logger::crash().critical("VEH: {} (0x{:08X}) at 0x{:0{}X}",
                                     exception_code_name(code),
                                     code,
                                     address,
                                     k_addr_digits);
        } else {
            logger::crash().critical("VEH: {} (0x{:08X}) at {}+0x{:X}",
                                     exception_code_name(code),
                                     code,
                                     frame.module,
                                     frame.module_offset);
        }
        log_access_violation_detail(rec, "VEH: ");
        logger::crash().critical("VEH: IP={:0{}X} SP={:0{}X} FP={:0{}X}",
                                 context_ip(ctx),
                                 k_addr_digits,
                                 context_sp(ctx),
                                 k_addr_digits,
                                 context_fp(ctx),
                                 k_addr_digits);
    }

    namespace {
        // Formats `bytes` as uppercase hex pairs separated by spaces, cut at the end of `out`.
        auto format_hex(std::span<char> out, std::span<const std::uint8_t> bytes)
            -> std::string_view {
            std::size_t written = 0;
            for (const auto [i, value] : std::views::enumerate(bytes)) {
                written +=
                    util::format_into(out.subspan(written), "{}{:02X}", i > 0 ? " " : "", value)
                        .size();
            }
            return {out.data(), written};
        }

        void log_patch_bytes(const patch_registry::Entry &patch) {
            const auto original = std::span {patch.original_bytes}.first(patch.original_size);
            std::array<char, std::tuple_size_v<decltype(patch_registry::Entry::original_bytes)> * 3>
                hex {};
            logger::crash().critical("VEH: >>> Original: {}", format_hex(hex, original));

            // We are already handling a fault, and the patch site is a plausible
            // candidate for the page that caused it, so read it the way that fails
            // instead of faulting again inside the handler.
            decltype(patch_registry::Entry::original_bytes) current {};
            SIZE_T                                          read = 0;
            if (ReadProcessMemory(GetCurrentProcess(),
                                  reinterpret_cast<const void *>(patch.base),
                                  current.data(),
                                  original.size(),
                                  &read) == FALSE) {
                logger::crash().critical("VEH: >>> Current:  <unreadable>");
                return;
            }
            logger::crash().critical("VEH: >>> Current:  {}",
                                     format_hex(hex, std::span {current}.first(read)));
        }
    } // namespace

    void log_patch_attribution(const patch_registry::Attribution &match) {
        const auto &patch = match.entry;
        switch (match.match) {
            case patch_registry::Match::contains:
                logger::crash().critical(
                    "VEH: >>> Address patched by hook '{}' ({}, {} bytes at 0x{:X})",
                    patch.hook_name,
                    patch.type == patch_registry::Type::mid_hook ? "mid_hook" : "byte_write",
                    patch.size,
                    patch.base);
                log_patch_bytes(patch);
                return;
            case patch_registry::Match::nearby:
                logger::crash().critical("VEH: >>> Suspect: address is {} bytes from hook '{}' "
                                         "patch site (0x{:X}, {} bytes)",
                                         match.distance,
                                         patch.hook_name,
                                         patch.base,
                                         patch.size);
                return;
            case patch_registry::Match::busy:
                logger::crash().critical("VEH: >>> Patch registry busy, attribution skipped");
                return;
            case patch_registry::Match::none:
            default:
                return;
        }
    }

    namespace {
        // Whether the process is exiting: true from the start of ntdll's shutdown, before any
        // DLL detaches. By then every other thread is gone, and any lock one of them held stays
        // held. Resolved on each call so the fault path takes no once-flag lock.
        auto process_exiting() -> bool {
            auto *const in_progress =
                win32::module::proc<BOOLEAN NTAPI()>(GetModuleHandleW(L"ntdll.dll"),
                                                     "RtlDllShutdownInProgress");
            return in_progress != nullptr && in_progress() != FALSE;
        }
    } // namespace

    ReportGate::ReportGate() noexcept
        : m_held(!process_exiting() &&
                 g_reporter.compare_exchange_strong(m_holder,
                                                    GetCurrentThreadId(),
                                                    std::memory_order_acquire,
                                                    std::memory_order_relaxed)) {}

    auto ReportGate::reentered() const noexcept -> bool {
        return m_holder == GetCurrentThreadId();
    }

    void ReportGate::end() noexcept {
        if (m_held) {
            m_held = false;
            g_reporter.store(0, std::memory_order_release);
        }
    }

    auto fault_filter(EXCEPTION_POINTERS *ep, std::string_view hook_name) -> int {
        return fault_filter_impl(ep, hook_name);
    }
} // namespace diagnostics
