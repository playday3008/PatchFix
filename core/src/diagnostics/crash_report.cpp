#include "core/diagnostics/crash_report.hpp"

#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <array>
#include <format>
#include <ranges>
#include <span>
#include <string_view>

#include <Windows.h>

#include <spdlog/spdlog.h>

#include "core/logger.hpp"

#include "core/arch.hpp"
#include "core/diagnostics/minidump.hpp"
#include "core/diagnostics/patch_registry.hpp"
#include "core/diagnostics/stack_walker.hpp"

namespace diagnostics {
    namespace {
        // Hex digits of an address on this architecture, as a {:0{}X} width.
        constexpr int k_addr_digits = sizeof(std::uintptr_t) * 2;

        // Long enough for a full path on a typical install; a longer one is reported as a raw
        // address rather than by a base name taken from a cut-off path.
        constexpr DWORD k_module_path_size = 1024;
        // A path component is at most 255 UTF-16 units, each at most three UTF-8 bytes.
        constexpr std::size_t k_module_name_utf8_size = std::size_t {255} * 3;

        // Base name of `handle` as UTF-8 in `out`, or empty on any failure. Stack buffers only,
        // unlike win32::module::file_name(), so it works while the heap is corrupt.
        auto module_base_name(HMODULE handle, std::span<char, k_module_name_utf8_size> out)
            -> std::string_view {
            std::array<wchar_t, k_module_path_size> path {};
            const DWORD len = GetModuleFileNameW(handle, path.data(), k_module_path_size);
            if (len == 0 || len >= k_module_path_size) {
                return {};
            }
            const std::wstring_view full {path.data(), len};
            const auto              name  = full.substr(full.find_last_of(L"\\/") + 1);
            const int               bytes = WideCharToMultiByte(CP_UTF8,
                                                                0,
                                                                name.data(),
                                                                static_cast<int>(name.size()),
                                                                out.data(),
                                                                static_cast<int>(out.size()),
                                                                nullptr,
                                                                nullptr);
            return {out.data(), static_cast<std::size_t>(bytes > 0 ? bytes : 0)};
        }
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
        void log_access_violation_detail(const EXCEPTION_RECORD *rec) {
            if (rec->NumberParameters < 2) {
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

            logger::crash().critical("  Access violation: {} at address 0x{:0{}X}",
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

        void log_stack_trace(std::span<const StackFrame> frames) {
            logger::crash().critical("  Stack trace ({} frames):", frames.size());
            for (const auto [i, frame] : std::views::enumerate(frames)) {
                if (frame.module_base != 0) {
                    if (frame.has_symbol) {
                        logger::crash().critical("    #{:02d}  {}+0x{:X} ({} +0x{:X})",
                                                 i,
                                                 frame.module_name,
                                                 frame.module_offset,
                                                 frame.symbol_name.data(),
                                                 frame.symbol_offset);
                    } else {
                        logger::crash().critical("    #{:02d}  {}+0x{:X}",
                                                 i,
                                                 frame.module_name,
                                                 frame.module_offset);
                    }
                } else {
                    logger::crash().critical("    #{:02d}  0x{:0{}X}",
                                             i,
                                             frame.address,
                                             k_addr_digits);
                }
            }
        }

        // Reporting allocates, takes the logger mutex and loads dbghelp. If the
        // original fault happened inside the allocator or under the loader lock,
        // doing any of that again on the same thread deadlocks or double-faults,
        // and the report that would have explained the crash never appears.
        thread_local bool tl_in_fault_handler = false;

        auto fault_filter_impl(EXCEPTION_POINTERS *ep, std::string_view context) -> int {
            auto code = static_cast<std::uint32_t>(ep->ExceptionRecord->ExceptionCode);
            if (!is_hardware_exception(code) || code == EXCEPTION_STACK_OVERFLOW) {
                return EXCEPTION_CONTINUE_SEARCH;
            }
            if (tl_in_fault_handler) {
                return EXCEPTION_CONTINUE_SEARCH;
            }

            tl_in_fault_handler = true;
            log_crash_report(ep, context);
            minidump::write(ep);
            tl_in_fault_handler = false;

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
        auto *rec       = ep->ExceptionRecord;
        auto  code      = static_cast<std::uint32_t>(rec->ExceptionCode);
        auto &crash_log = logger::crash();

        crash_log.critical("=== CRASH in {} ===", context_name);
        crash_log.critical("  Exception: {} (0x{:08X}) at 0x{:0{}X}",
                           exception_code_name(code),
                           code,
                           reinterpret_cast<std::uintptr_t>(rec->ExceptionAddress),
                           k_addr_digits);

        if (code == EXCEPTION_ACCESS_VIOLATION) {
            log_access_violation_detail(rec);
        }

        log_registers(ep->ContextRecord);

        std::array<StackFrame, k_max_frames> buf {};
        auto                                 frames = capture_stack(ep->ContextRecord, buf);
        resolve_modules(frames);
        resolve_symbols(frames);
        log_stack_trace(frames);

        crash_log.critical("=== END CRASH REPORT ===");
        crash_log.flush();
    }

    auto format_fault_location(std::span<char> out, const FaultSummary &fault) -> std::string_view {
        const auto size   = static_cast<std::ptrdiff_t>(out.size());
        const auto result = fault.module_name.empty()
                                ? std::format_to_n(out.data(),
                                                   size,
                                                   "VEH: {} (0x{:08X}) at 0x{:0{}X}",
                                                   exception_code_name(fault.code),
                                                   fault.code,
                                                   fault.address,
                                                   k_addr_digits)
                                : std::format_to_n(out.data(),
                                                   size,
                                                   "VEH: {} (0x{:08X}) at {}+0x{:X}",
                                                   exception_code_name(fault.code),
                                                   fault.code,
                                                   fault.module_name,
                                                   fault.module_offset);
        return {out.data(), result.out};
    }

    auto format_fault_registers(std::span<char> out, const FaultSummary &fault)
        -> std::string_view {
        const auto result = std::format_to_n(out.data(),
                                             static_cast<std::ptrdiff_t>(out.size()),
                                             "VEH: IP={:0{}X} SP={:0{}X} FP={:0{}X}",
                                             fault.ip,
                                             k_addr_digits,
                                             fault.sp,
                                             k_addr_digits,
                                             fault.fp,
                                             k_addr_digits);
        return {out.data(), result.out};
    }

    void log_crash_report_lightweight(EXCEPTION_POINTERS *ep) {
        const auto *rec = ep->ExceptionRecord;
        const auto *ctx = ep->ContextRecord;

        FaultSummary fault {
            .code    = static_cast<std::uint32_t>(rec->ExceptionCode),
            .address = reinterpret_cast<std::uintptr_t>(rec->ExceptionAddress),
            .ip      = context_ip(ctx),
            .sp      = context_sp(ctx),
            .fp      = context_fp(ctx),
        };

        std::array<char, k_module_name_utf8_size> module_name {};
        HMODULE                                   hModule = nullptr;
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                   GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               reinterpret_cast<LPCSTR>(fault.address),
                               &hModule) != FALSE) {
            fault.module_name   = module_base_name(hModule, module_name);
            fault.module_offset = fault.address - reinterpret_cast<std::uintptr_t>(hModule);
        }

        std::array<char, 512> line {};
        logger::write_crash_line(format_fault_location(line, fault));
        logger::write_crash_line(format_fault_registers(line, fault));
    }

    auto format_hex(std::span<char> out, std::span<const std::uint8_t> bytes) -> std::string_view {
        std::size_t written = 0;
        for (const auto [i, value] : std::views::enumerate(bytes)) {
            const auto rest   = out.subspan(written);
            const auto result = std::format_to_n(rest.data(),
                                                 static_cast<std::ptrdiff_t>(rest.size()),
                                                 "{}{:02X}",
                                                 i > 0 ? " " : "",
                                                 value);
            written += static_cast<std::size_t>(result.out - rest.data());
        }
        return {out.data(), written};
    }

    auto format_patch_match(std::span<char>                    out,
                            const patch_registry::Attribution &match,
                            std::uintptr_t                     ip) -> std::string_view {
        const auto  size  = static_cast<std::ptrdiff_t>(out.size());
        const auto &patch = match.entry;
        switch (match.match) {
            case patch_registry::Match::contains:
                return {out.data(),
                        std::format_to_n(
                            out.data(),
                            size,
                            "VEH: >>> Address patched by hook '{}' ({}, {} bytes at 0x{:X})",
                            patch.hook_name,
                            patch.type == patch_registry::Type::mid_hook ? "mid_hook"
                                                                         : "byte_write",
                            patch.size,
                            patch.base)
                            .out};
            case patch_registry::Match::nearby: {
                const auto past_end = patch.base + patch.size;
                const auto distance = ip >= past_end ? ip - past_end : patch.base - ip;
                return {
                    out.data(),
                    std::format_to_n(out.data(),
                                     size,
                                     "VEH: >>> Suspect: address is {} bytes from hook '{}' patch "
                                     "site (0x{:X}, {} bytes)",
                                     distance,
                                     patch.hook_name,
                                     patch.base,
                                     patch.size)
                        .out};
            }
            case patch_registry::Match::busy:
                return {out.data(),
                        std::format_to_n(out.data(),
                                         size,
                                         "VEH: >>> Patch registry busy, attribution skipped")
                            .out};
            case patch_registry::Match::none:
            default:
                return {};
        }
    }

    void log_patch_attribution(const patch_registry::Attribution &match, std::uintptr_t ip) {
        std::array<char, 512> line {};
        const auto            header = format_patch_match(line, match, ip);
        if (header.empty()) {
            return;
        }
        logger::write_crash_line(header);
        if (match.match != patch_registry::Match::contains) {
            return;
        }

        const auto &patch    = match.entry;
        const auto  original = std::span {patch.original_bytes}.first(
            std::min<std::size_t>(patch.original_size, patch.original_bytes.size()));
        std::array<char, std::tuple_size_v<decltype(patch_registry::Entry::original_bytes)> * 3>
                   hex {};
        const auto write_bytes = [&](std::string_view              label,
                                     std::span<const std::uint8_t> bytes) -> void {
            const auto result = std::format_to_n(line.data(),
                                                 static_cast<std::ptrdiff_t>(line.size()),
                                                 "VEH: >>> {}{}",
                                                 label,
                                                 format_hex(hex, bytes));
            logger::write_crash_line({line.data(), result.out});
        };
        write_bytes("Original: ", original);

        // We are already handling a fault, and the patch site is a plausible
        // candidate for the page that caused it, so read it the way that fails
        // instead of faulting again inside the handler.
        std::array<std::uint8_t, 64> current {};
        const auto                   copy_size = std::min(original.size(), current.size());
        SIZE_T                       read      = 0;
        if (ReadProcessMemory(GetCurrentProcess(),
                              reinterpret_cast<const void *>(patch.base),
                              current.data(),
                              copy_size,
                              &read) == FALSE) {
            logger::write_crash_line("VEH: >>> Current:  <unreadable>");
            return;
        }
        write_bytes("Current:  ", std::span {current}.first(read));
    }

    auto fault_filter(EXCEPTION_POINTERS *ep, std::string_view hook_name) -> int {
        return fault_filter_impl(ep, hook_name);
    }
} // namespace diagnostics
