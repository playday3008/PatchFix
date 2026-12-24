#pragma once

#include <filesystem>

#include <Windows.h>

namespace diagnostics::minidump {
    /// Resolves MiniDumpWriteDump and fixes where dumps go:
    /// `prefix.YYYYMMDD_HHMMSS.mmm_threadid.dmp`. Call once at startup, before any write(), so
    /// write() neither loads dbghelp nor looks up a path inside a crash handler. Dumps stay off,
    /// and init() logs why, when dbghelp is missing or `prefix` is longer than 1024 UTF-16 units.
    void init(const std::filesystem::path &prefix);

    /// Writes a dump of the process for `ep` to a new file named as init() fixed, never replacing
    /// an existing one. Logs the file name through `logger::crash()` without allocating;
    /// MiniDumpWriteDump itself allocates, and a fault inside it costs only the dump. A null `ep`
    /// writes a dump with no exception record, for a hang: every thread's stack as it is at the
    /// time of the call.
    void write(EXCEPTION_POINTERS *ep);
} // namespace diagnostics::minidump
