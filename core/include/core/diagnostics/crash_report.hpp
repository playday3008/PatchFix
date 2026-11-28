#pragma once

#include <cstdint>

#include <string_view>

#include <Windows.h>

namespace diagnostics {
    /// Instruction, stack and frame pointer of a CONTEXT, for either architecture.
    [[nodiscard]] inline auto context_ip(const CONTEXT *ctx) -> std::uintptr_t {
#if defined(_X86_)
        return static_cast<std::uintptr_t>(ctx->Eip);
#elif defined(_AMD64_)
        return static_cast<std::uintptr_t>(ctx->Rip);
#elif defined(_ARM64_)
        return static_cast<std::uintptr_t>(ctx->Pc);
#else
#    error Unsupported architecture
#endif
    }
    [[nodiscard]] inline auto context_sp(const CONTEXT *ctx) -> std::uintptr_t {
#if defined(_X86_)
        return static_cast<std::uintptr_t>(ctx->Esp);
#elif defined(_AMD64_)
        return static_cast<std::uintptr_t>(ctx->Rsp);
#elif defined(_ARM64_)
        return static_cast<std::uintptr_t>(ctx->Sp);
#else
#    error Unsupported architecture
#endif
    }
    [[nodiscard]] inline auto context_fp(const CONTEXT *ctx) -> std::uintptr_t {
#if defined(_X86_)
        return static_cast<std::uintptr_t>(ctx->Ebp);
#elif defined(_AMD64_)
        return static_cast<std::uintptr_t>(ctx->Rbp);
#elif defined(_ARM64_)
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
