#pragma once

namespace diagnostics::crash_handler {
    /// Adds a vectored exception handler, last in the chain, that only logs. For a hardware
    /// exception other than stack overflow it writes a short report when the fault is in the
    /// plugin, at or within 64 bytes of a recorded patch (with the patching hook named), or
    /// anywhere else for the first 8 such faults. Always continues the search and leaves the
    /// thread's last error as it found it. A second call is a no-op.
    void install();

    /// Removes the handler `install()` added. No-op when not installed.
    void uninstall();
} // namespace diagnostics::crash_handler
