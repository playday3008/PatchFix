#pragma once

#include <cstddef>
#include <cstdint>

#include <expected>
#include <string>

#include "core/arch.hpp"

namespace mem::trampoline_pool {
    inline constexpr std::size_t k_size = 0x1'0000;

    /// Whether the main image gets a pool. SafetyHook relocates a RIP-relative
    /// instruction only into a trampoline within rel32 reach, and an x64 game
    /// can claim all of that range. ARM64 branches reach less than rel32, so it
    /// needs one at least as much. An x86 address space is at most 4 GB, so a
    /// game rarely fills the 2 GB around its image; x86 keeps no pool.
#ifdef PATCHFIX_ARCH_X86
    inline constexpr bool k_needed = false;
#elifdef PATCHFIX_ARCH_X64
    inline constexpr bool k_needed = true;
#elifdef PATCHFIX_ARCH_ARM64
    inline constexpr bool k_needed = true;
#else
#    error Unsupported architecture
#endif

    /// Reserves k_size bytes within rel32 reach of both lo and hi and keeps them
    /// for later hooks, so their trampolines can use a 5-byte jump even once the
    /// rest of that range is taken. Returns the address of the reserved block.
    [[nodiscard]] auto reserve(std::uintptr_t lo, std::uintptr_t hi)
        -> std::expected<std::uintptr_t, std::string>;

    /// Runs reserve() over the main executable's image and stores the result.
    /// Does nothing unless k_needed.
    void reserve_near_main_image();

    /// Logs where reserve_near_main_image() put the pool, or why it could not.
    /// Separate from reserving because that runs before the logger exists.
    void log_main_image_reservation();
} // namespace mem::trampoline_pool
