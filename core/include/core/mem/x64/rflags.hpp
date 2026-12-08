#pragma once

#include "core/mem/x86/eflags.hpp" // IWYU pragma: export

namespace mem::x64 {
    /// RFLAGS: EFLAGS zero-extended, every bit in the same place.
    namespace rflags = x86::eflags;
} // namespace mem::x64
