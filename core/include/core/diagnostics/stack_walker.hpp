#pragma once

#include <cstddef>
#include <cstdint>

#include <array>
#include <span>
#include <string_view>

#include <Windows.h>

namespace diagnostics {
    /// Frame capacity of the buffer the crash report hands `capture_stack()`.
    inline constexpr std::size_t k_max_frames = 64;
    /// Size of `StackFrame::symbol_name`, terminator included.
    inline constexpr std::size_t k_max_sym_len = 256;
    /// Capacity of `StackFrame::module_name` in UTF-8 bytes.
    inline constexpr std::size_t k_max_module_name_len = 128;

    /// One frame of a captured stack, filled in stages: `capture_stack()` sets `address` (the
    /// faulting instruction for the first frame, return addresses after it), `resolve_modules()`
    /// the module fields, `resolve_symbols()` the symbol ones.
    struct StackFrame {
        // NOLINTBEGIN(misc-non-private-member-variables-in-classes)
        std::uintptr_t address {};       ///< Absolute code address.
        std::uintptr_t module_base {};   ///< 0 when no module contains `address`.
        std::uintptr_t module_offset {}; ///< `address - module_base`.
        /// Storage for `module()`; not null-terminated.
        std::array<char, k_max_module_name_len> module_name {};
        std::size_t                     module_name_len {}; ///< Bytes of `module_name` in use.
        std::array<char, k_max_sym_len> symbol_name {};     ///< Null-terminated, may be truncated.
        std::uintptr_t                  symbol_offset {};   ///< Bytes from the symbol to `address`.
        bool                            has_symbol {}; ///< Whether the symbol fields are valid.
        // NOLINTEND(misc-non-private-member-variables-in-classes)

        /// File name of the module, UTF-8. Empty when no module contains `address` or the name did
        /// not fit.
        [[nodiscard]] auto module() const -> std::string_view {
            return {module_name.data(), module_name_len};
        }
    };

    /// Loads dbghelp and starts its symbol session. Call once at startup; the crash path only reads
    /// what this sets up.
    void init_dbghelp();

    /// Walks the stack of the thread that raised `ctx`, which must be the calling thread. Never
    /// faults: a corrupt stack ends the walk early. On x86 the walk needs dbghelp, and when
    /// `init_dbghelp()` did not succeed, another thread holds dbghelp, or dbghelp faulted, it
    /// records only the faulting frame, plus its caller after a call through null. A fault inside
    /// dbghelp keeps the frames found so far and turns dbghelp off for the rest of the session.
    /// @param ctx Copied before the walk; the caller's context is not modified.
    /// @param buf Receives one frame per entry, only `address` set; the walk stops when it is full.
    /// @return The filled prefix of `buf`.
    auto capture_stack(const CONTEXT *ctx, std::span<StackFrame> buf) -> std::span<StackFrame>;

    /// Fills the module fields of every frame whose address lies in a loaded module. Frames outside
    /// any module keep `module_base` at 0. Does not allocate.
    void resolve_modules(std::span<StackFrame> frames);

    /// Looks up symbol names through dbghelp. Leaves every frame unresolved when `init_dbghelp()`
    /// did not succeed, another thread holds dbghelp, rather than waiting on it, or an earlier
    /// dbghelp call faulted; a fault partway through leaves the remaining frames unresolved.
    void resolve_symbols(std::span<StackFrame> frames);
} // namespace diagnostics
