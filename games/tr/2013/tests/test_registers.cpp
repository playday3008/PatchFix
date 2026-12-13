#include <cstdint>

#include <catch2/catch_test_macros.hpp>

#include "core/mem/hook.hpp"

#include "games/tr/2013/registers.hpp"

using games::tr::tr2013::gpr;

// ModRM register numbering: eax, ecx, edx, ebx, esp, ebp, esi, edi.
TEST_CASE("gpr maps ModRM register numbers to the saved registers", "[tr2013][registers]") {
    mem::Registers regs {};
    CHECK(&gpr(regs, 0) == &regs.eax);
    CHECK(&gpr(regs, 1) == &regs.ecx);
    CHECK(&gpr(regs, 2) == &regs.edx);
    CHECK(&gpr(regs, 3) == &regs.ebx);
    CHECK(&gpr(regs, 4) == &regs.esp);
    CHECK(&gpr(regs, 5) == &regs.ebp);
    CHECK(&gpr(regs, 6) == &regs.esi);
    CHECK(&gpr(regs, 7) == &regs.edi);
}
