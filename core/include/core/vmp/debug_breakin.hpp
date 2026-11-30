#pragma once

#include <string_view>

namespace vmp::debug_breakin {
    /// Outcome of `restore`.
    enum class State : unsigned char {
        clean,       ///< no patch present
        restored,    ///< was patched, original bytes written back
        patched,     ///< patched, and the write failed
        unavailable, ///< could not read ntdll or locate the export
    };

    /// Undoes VMProtect's patch of `ntdll!DbgUiRemoteBreakin` so a debugger can attach.
    ///
    /// VMProtect's debugger check redirects `ntdll!DbgUiRemoteBreakin` to a stub whose whole body
    /// is `TerminateProcess(GetCurrentProcess(), 0xDEADC0DE)`, so the thread the OS injects on
    /// `DebugActiveProcess` kills the process instead of raising the breakpoint a debugger
    /// expects. That thread is created by the debug subsystem rather than by the process.
    ///
    /// Restoring the five-byte prologue from the copy of ntdll on disk puts the function back to
    /// what the loader mapped, so an attach behaves normally. Call it only after the packer has
    /// run, because the packer installs the hook during startup and would overwrite an earlier
    /// restore. Always returns `State::unavailable` on ARM64.
    auto restore() -> State;

    /// Lowercase enumerator name of `state` for logging; an out-of-range value reads
    /// `"unavailable"`.
    [[nodiscard]] auto state_name(State state) -> std::string_view;
} // namespace vmp::debug_breakin
