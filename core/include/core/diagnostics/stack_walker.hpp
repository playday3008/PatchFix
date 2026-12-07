#pragma once

#include <cstddef>
#include <cstdint>

#include <span>
#include <string_view>

#include <Windows.h>

namespace diagnostics {
    /// Frame capacity of the buffer the crash report hands `capture_stack()`.
    inline constexpr std::size_t k_max_frames = 64;
    /// Longest module file name, in UTF-8 bytes, that `resolve_frames()` reports.
    inline constexpr std::size_t k_max_module_name_len = 128;

    /// One frame of a captured stack with its module and symbol. The names point into storage of
    /// whoever filled the frame.
    struct StackFrame {
        std::uintptr_t   address {};       ///< Absolute code address.
        std::uintptr_t   module_base {};   ///< 0 when no module contains `address`.
        std::uintptr_t   module_offset {}; ///< `address - module_base`.
        std::string_view module;           ///< File name of the module, UTF-8. Empty when no module
                                           ///< contains `address` or the name did not fit.
        std::string_view symbol;           ///< Symbol name, may be truncated. Empty when unknown.
        std::uintptr_t   symbol_offset {}; ///< Bytes from the symbol to `address`.
    };

    /// Receives each frame `resolve_frames()` resolves, with its index in the stack.
    using FrameSink = void (*)(std::size_t index, const StackFrame &frame);

    /// Loads dbghelp and starts its symbol session. Call once at startup; the crash path only reads
    /// what this sets up.
    void init_dbghelp();

    /// Walks the stack of the thread that raised `ctx`, which must be the calling thread. Never
    /// faults: a corrupt stack ends the walk early. On x86 the walk needs dbghelp, and when
    /// `init_dbghelp()` did not succeed, another thread holds dbghelp, or dbghelp faulted, it
    /// records only the faulting frame, plus its caller after a call through null. A fault inside
    /// dbghelp keeps the frames found so far and turns dbghelp off for the rest of the session.
    /// @param ctx Copied before the walk; the caller's context is not modified.
    /// @param buf Receives one code address per frame: the faulting instruction first, return
    /// addresses after it. The walk stops when it is full.
    /// @return The filled prefix of `buf`.
    auto capture_stack(const CONTEXT *ctx, std::span<std::uintptr_t> buf)
        -> std::span<std::uintptr_t>;

    /// The frame at `address` with its module fields filled and no symbol, the module name written
    /// into `name`. Does not allocate and does not use dbghelp.
    auto resolve_module(std::uintptr_t address, std::span<char> name) -> StackFrame;

    /// Resolves each of `addresses`, a stack as `capture_stack()` returns it, to its module and
    /// symbol, and passes it to `sink` before resolving the next; the frame's names stay valid
    /// only during that call. Allocates only inside dbghelp. Symbols stay empty when
    /// `init_dbghelp()` did not succeed, another thread holds dbghelp, rather than waiting on it,
    /// or a dbghelp call faulted, then or earlier. Holds dbghelp throughout, so `sink` must not
    /// call into the stack walker.
    void resolve_frames(std::span<const std::uintptr_t> addresses, FrameSink sink);
} // namespace diagnostics
