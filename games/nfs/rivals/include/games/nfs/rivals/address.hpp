#pragma once

#include <cstdint>

#include <bit>

namespace games::nfs::rivals {
    /// Address of an object or a function as an integer, the form the hooks compare, key their
    /// maps by and log.
    template<typename T>
    [[nodiscard]] auto address_of(T *pointer) -> std::uintptr_t {
        return std::bit_cast<std::uintptr_t>(pointer);
    }
} // namespace games::nfs::rivals
