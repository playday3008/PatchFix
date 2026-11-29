#pragma once

#include <cstddef>
#include <cstdint>

#include <optional>

namespace mem::insn {
    /// Target of a relative operand of `sizeof_operand` bytes (1, 2 or 4) at `addr`, measured from
    /// the end of the operand.
    auto read_rel(std::uintptr_t addr, std::size_t sizeof_operand = 4) -> std::uintptr_t;

    /// Destination of the call or jump at `addr`: `E8`/`E9` rel32, or `FF 15`/ `FF 25` through a
    /// pointer. `std::nullopt` for any other instruction.
    auto branch_target(std::uintptr_t addr) -> std::optional<std::uintptr_t>;
} // namespace mem::insn
