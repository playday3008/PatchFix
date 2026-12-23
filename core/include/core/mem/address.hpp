#pragma once

#include <cstdint>

#include <bit>

namespace mem {
    /// Address of an object or a function as an integer, the form hooks compare, log and write to
    /// registers. `start_lifetime_as` goes the other way for an object.
    template<typename T>
    [[nodiscard]] auto address_of(T *pointer) noexcept -> std::uintptr_t {
        return std::bit_cast<std::uintptr_t>(pointer);
    }
} // namespace mem
