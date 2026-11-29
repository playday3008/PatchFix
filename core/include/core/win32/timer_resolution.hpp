#pragma once

namespace win32::timer_resolution {
    /// Raises the process timer resolution to 1 ms so `Sleep` stops rounding up to the ~15.6 ms
    /// default quantum. Idempotent and thread-safe: repeated calls raise it once. Returns false if
    /// `timeBeginPeriod` rejects the request.
    auto raise() -> bool;

    /// Drops the resolution raised by `raise`. No-op if unraised.
    void restore();
} // namespace win32::timer_resolution
