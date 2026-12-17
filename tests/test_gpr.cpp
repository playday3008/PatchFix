#include <cstdint>

#include <catch2/catch_test_macros.hpp>

#include "core/arch.hpp"
#include "core/mem/gpr.hpp"
#include "core/mem/hook.hpp"

// ModRM register numbering: ax, cx, dx, bx, sp, bp, si, di. 4 (the stack pointer) is not offered.
TEST_CASE("gpr maps ModRM register numbers to the saved registers", "[mem][gpr]") {
    mem::Registers regs {};
#ifdef PATCHFIX_ARCH_X86
    CHECK(&mem::gpr(regs, 0) == &regs.eax);
    CHECK(&mem::gpr(regs, 1) == &regs.ecx);
    CHECK(&mem::gpr(regs, 2) == &regs.edx);
    CHECK(&mem::gpr(regs, 3) == &regs.ebx);
    CHECK(&mem::gpr(regs, 5) == &regs.ebp);
    CHECK(&mem::gpr(regs, 6) == &regs.esi);
    CHECK(&mem::gpr(regs, 7) == &regs.edi);
#elifdef PATCHFIX_ARCH_X64
    CHECK(&mem::gpr(regs, 0) == &regs.rax);
    CHECK(&mem::gpr(regs, 1) == &regs.rcx);
    CHECK(&mem::gpr(regs, 2) == &regs.rdx);
    CHECK(&mem::gpr(regs, 3) == &regs.rbx);
    CHECK(&mem::gpr(regs, 5) == &regs.rbp);
    CHECK(&mem::gpr(regs, 6) == &regs.rsi);
    CHECK(&mem::gpr(regs, 7) == &regs.rdi);
#elifdef PATCHFIX_ARCH_ARM64
    static_assert(false, "safetyhook::Context has no ARM64 layout");
#else
#    error Unsupported architecture
#endif
}
