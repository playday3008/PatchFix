#pragma once

#include <Windows.h>

namespace diagnostics::minidump {
    /// Resolves MiniDumpWriteDump. Call once at startup, so write() never loads dbghelp inside a
    /// crash handler.
    void init();

    /// Writes a dump of the process for `ep` next to the plugin, if init() found MiniDumpWriteDump.
    /// Builds the path and logs through `logger::crash()` without allocating; MiniDumpWriteDump
    /// itself allocates, and a fault inside it costs only the dump.
    void write(EXCEPTION_POINTERS *ep);
} // namespace diagnostics::minidump
