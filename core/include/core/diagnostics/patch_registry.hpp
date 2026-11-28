#pragma once

#include <cstddef>
#include <cstdint>

#include <array>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace diagnostics::patch_registry {
    enum class Type : std::uint8_t { mid_hook, byte_write };

    struct Entry {
        std::uintptr_t               base {};
        std::size_t                  size {};
        std::array<std::uint8_t, 64> original_bytes {};
        std::uint8_t                 original_size {};
        std::string_view             hook_name;
        Type                         type {};
    };

    void add(std::uintptr_t                base,
             std::size_t                   size,
             std::span<const std::uint8_t> original,
             std::string_view              hook_name,
             Type                          type);

    // Returned by value: a pointer into the backing vector outlives the lock that
    // guards it, and a concurrent add() can reallocate and invalidate it
    // while the crash path is still reading through it.
    auto find(std::uintptr_t addr) -> std::optional<Entry>;

    auto find_nearby(std::uintptr_t addr, std::size_t threshold = 64) -> std::optional<Entry>;

    auto all() -> std::vector<Entry>;
} // namespace diagnostics::patch_registry
