#pragma once

#include <cstddef>
#include <cstdint>

#include <optional>

namespace mem::protect {
    enum class Method : std::uint8_t { virtual_protect, nt_protect };

    void set_method(Method method);

    auto method() -> Method;
} // namespace mem::protect

namespace mem::detail {
    auto protect(std::uintptr_t addr, std::size_t size, std::uint32_t new_protect)
        -> std::optional<std::uint32_t>;

    void unprotect(std::uintptr_t addr, std::size_t size, std::uint32_t old_protect);
} // namespace mem::detail
