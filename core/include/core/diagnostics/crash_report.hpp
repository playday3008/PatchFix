#pragma once

#include <cstdint>

#include <string_view>

#include <Windows.h>

#include "core/arch.hpp"

namespace diagnostics {
    /// Instruction, stack and frame pointer of a CONTEXT, for either architecture.
    [[nodiscard]] inline auto context_ip(const CONTEXT *ctx) -> std::uintptr_t {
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
    [[nodiscard]] inline auto context_sp(const CONTEXT *ctx) -> std::uintptr_t {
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
    [[nodiscard]] inline auto context_fp(const CONTEXT *ctx) -> std::uintptr_t {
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

    auto exception_code_name(std::uint32_t code) -> std::string_view;
    auto is_hardware_exception(std::uint32_t code) -> bool;

    [[nodiscard]] auto fault_filter(EXCEPTION_POINTERS *ep, std::string_view hook_name) -> int;

    void log_crash_report(EXCEPTION_POINTERS *ep, std::string_view context_name);
    void log_crash_report_lightweight(EXCEPTION_POINTERS *ep);
    void log_patch_attribution(EXCEPTION_POINTERS *ep);
} // namespace diagnostics
