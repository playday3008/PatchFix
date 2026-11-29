#pragma once

#include <cstddef>
#include <cstdint>

#include <expected>
#include <string>

#include "core/arch.hpp"

namespace mem::trampoline_pool {
    /// Size of the pool in bytes (64 KiB), one block shared by every later hook.
    inline constexpr std::size_t k_size = 0x1'0000;

    /// Whether the main image gets a pool. x86 keeps none: a game rarely fills the 2 GB around its
    /// image in a 4 GB address space.
    inline constexpr bool k_needed =
#ifdef PATCHFIX_ARCH_X86
        false;
#elifdef PATCHFIX_ARCH_X64
        true;
#elifdef PATCHFIX_ARCH_ARM64
        true;
#else
#    error Unsupported architecture
#endif

    /// How far from the hooked code a trampoline may sit: rel32 on x86 and x64, +-128 MB (`B`) on
    /// ARM64.
    inline constexpr std::size_t k_reach =
#if defined(PATCHFIX_ARCH_X86) || defined(PATCHFIX_ARCH_X64)
        0x7FFF'FFFF;
#elifdef PATCHFIX_ARCH_ARM64
        0x07FF'FFFF;
#else
#    error Unsupported architecture
#endif

    /// Reserves `k_size` bytes within `k_reach` of both `lo` and `hi` and keeps them for later
    /// hooks, so their trampolines can use a direct branch even once the rest of that range is
    /// taken. Returns the address of the reserved block, or the SafetyHook allocator error name.
    [[nodiscard]] auto reserve(std::uintptr_t lo, std::uintptr_t hi)
        -> std::expected<std::uintptr_t, std::string>;

    /// Runs `reserve()` over the main executable's image and stores the result. Does nothing unless
    /// `k_needed`.
    void reserve_near_main_image();

    /// Logs where `reserve_near_main_image()` put the pool, or why it could not. Separate from
    /// reserving because that runs before the logger exists.
    void log_main_image_reservation();
} // namespace mem::trampoline_pool
