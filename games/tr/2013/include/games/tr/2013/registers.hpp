#pragma once

#include <cstdint>

#include <utility>

#include "core/mem/hook.hpp"

namespace games::tr::tr2013 {
    /// The saved general-purpose register that x86 ModRM numbers `index` (0 = eax, 1 = ecx,
    /// 2 = edx, 3 = ebx, 4 = esp, 5 = ebp, 6 = esi, 7 = edi), for hooks whose register is read
    /// from the patched instruction. `index` must be below 8.
    [[nodiscard]] inline auto gpr(mem::Registers &regs, std::uint8_t index) -> std::uintptr_t & {
        switch (index) {
            case 0:
                return regs.eax;
            case 1:
                return regs.ecx;
            case 2:
                return regs.edx;
            case 3:
                return regs.ebx;
            case 4:
                return regs.esp;
            case 5:
                return regs.ebp;
            case 6:
                return regs.esi;
            case 7:
                return regs.edi;
            default:
                std::unreachable();
        }
    }
} // namespace games::tr::tr2013
