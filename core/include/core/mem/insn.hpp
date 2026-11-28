#pragma once

#include <cstddef>
#include <cstdint>

#include <optional>

namespace mem::insn {
    inline constexpr std::uint8_t op_nop         = 0x90;
    inline constexpr std::uint8_t op_ret         = 0xC3;
    inline constexpr std::uint8_t op_retn        = 0xC2;
    inline constexpr std::uint8_t op_call_rel32  = 0xE8;
    inline constexpr std::uint8_t op_jmp_rel32   = 0xE9;
    inline constexpr std::uint8_t op_indirect    = 0xFF;
    inline constexpr std::uint8_t modrm_call_rip = 0x15;
    inline constexpr std::uint8_t modrm_jmp_rip  = 0x25;

    /// Target of a relative operand of `sizeof_operand` bytes (1, 2 or 4) at
    /// `addr`, measured from the end of the operand.
    auto read_rel(std::uintptr_t addr, std::size_t sizeof_operand = 4) -> std::uintptr_t;

    /// Destination of the call or jump at `addr`: `E8`/`E9` rel32, or `FF 15`/
    /// `FF 25` through a pointer. nullopt for any other instruction.
    auto branch_target(std::uintptr_t addr) -> std::optional<std::uintptr_t>;
} // namespace mem::insn
