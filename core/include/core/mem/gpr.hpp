#pragma once

#include <cstdint>

#include <utility>

#include "core/arch.hpp"
#include "core/mem/hook.hpp"

namespace mem {
    /// The saved general-purpose register that a ModRM register field numbers `index`, for hooks
    /// that read which register to use from the patched instruction: 0 ax, 1 cx, 2 dx, 3 bx,
    /// 5 bp, 6 si, 7 di (`e` on x86, `r` on x64). `index` must be below 8 and not 4: that is the
    /// stack pointer, which a mid-hook must not move. REX-extended registers are not covered.
    [[nodiscard]] inline auto gpr(Registers &regs, std::uint8_t index) -> std::uintptr_t & {
#ifdef PATCHFIX_ARCH_X86
        switch (index) {
            case 0:
                return regs.eax;
            case 1:
                return regs.ecx;
            case 2:
                return regs.edx;
            case 3:
                return regs.ebx;
            case 5:
                return regs.ebp;
            case 6:
                return regs.esi;
            case 7:
                return regs.edi;
            default:
                std::unreachable();
        }
#elifdef PATCHFIX_ARCH_X64
        switch (index) {
            case 0:
                return regs.rax;
            case 1:
                return regs.rcx;
            case 2:
                return regs.rdx;
            case 3:
                return regs.rbx;
            case 5:
                return regs.rbp;
            case 6:
                return regs.rsi;
            case 7:
                return regs.rdi;
            default:
                std::unreachable();
        }
#elifdef PATCHFIX_ARCH_ARM64
        static_assert(false, "safetyhook::Context has no ARM64 layout");
#else
#    error Unsupported architecture
#endif
    }
} // namespace mem
