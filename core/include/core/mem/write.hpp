#pragma once

#include <cstddef>
#include <cstdint>

#include <array>
#include <bit>
#include <span>
#include <type_traits>

namespace mem {
    /// Copies `size` bytes from `data` over code or data at `addr`, lifting page protection for the
    /// write and flushing the instruction cache. While a hook is installing, the original bytes are
    /// recorded in the patch registry under its name. Returns `false` if the protection could not
    /// be changed.
    [[nodiscard]] auto write(std::uintptr_t addr, const void *data, std::size_t size) -> bool;

    /// Writes the bytes of `value` at `addr`, as the untyped overload does.
    template<typename T>
        requires std::is_trivially_copyable_v<T>
    [[nodiscard]] auto write(std::uintptr_t addr, const T &value) -> bool {
        const auto bytes = std::bit_cast<std::array<std::uint8_t, sizeof(T)>>(value);
        return write(addr, bytes.data(), bytes.size());
    }

    /// Reads a `T` at `addr`, which need not be aligned for `T`, with no protection change and no
    /// fault handling, so the memory must already be readable.
    template<typename T>
        requires std::is_trivially_copyable_v<T>
    auto read(std::uintptr_t addr) -> T {
        return std::bit_cast<T>(*reinterpret_cast<const std::array<std::byte, sizeof(T)> *>(addr));
    }

    /// Views `count` objects of type `T` at `addr`. Nothing checks the range: the caller vouches
    /// that it is mapped and holds `count` objects, and that `addr` is aligned for `T`.
    template<typename T = std::byte>
    auto span_at(std::uintptr_t addr, std::size_t count) -> std::span<T> {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunsafe-buffer-usage-in-container"
        return {reinterpret_cast<T *>(addr), count};
#pragma clang diagnostic pop
    }

    /// Views `count` objects of type `T` at `ptr`, with the same unchecked contract as the address
    /// overload.
    template<typename T>
    auto span_at(T *ptr, std::size_t count) -> std::span<T> {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunsafe-buffer-usage-in-container"
        return {ptr, count};
#pragma clang diagnostic pop
    }

    /// Overwrites `count` bytes at `addr` with NOPs, through the same path as `write`. On ARM64
    /// `addr` and `count` must be multiples of the 4-byte instruction size, or it returns `false`
    /// unwritten.
    [[nodiscard]] auto nop(std::uintptr_t addr, std::size_t count) -> bool;

    /// Writes a return at `addr` through the same path as `write`, popping `pop` bytes of arguments
    /// (`ret imm16`) when non-zero. ARM64 has no such return, so there `pop` must be zero and
    /// `addr` 4-byte aligned, or it returns `false` unwritten.
    [[nodiscard]] auto ret(std::uintptr_t addr, std::uint16_t pop = 0) -> bool;
} // namespace mem
