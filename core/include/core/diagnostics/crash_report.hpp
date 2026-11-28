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

    auto exception_code_name(std::uint32_t code) -> std::string_view;
    auto is_hardware_exception(std::uint32_t code) -> bool;

    [[nodiscard]] auto fault_filter(EXCEPTION_POINTERS *ep, std::string_view hook_name) -> int;

    void log_crash_report(EXCEPTION_POINTERS *ep, std::string_view context_name);
    void log_crash_report_lightweight(EXCEPTION_POINTERS *ep);
    void log_patch_attribution(EXCEPTION_POINTERS *ep);
} // namespace diagnostics
