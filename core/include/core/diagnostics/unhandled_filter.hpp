#pragma once

#include <Windows.h>

namespace diagnostics::unhandled_filter {
    /// Writes the crash report for `ep`. Runs under `__try`, so a fault inside it is swallowed and
    /// the chained filter still runs; skipped for stack overflows.
    using Reporter = void (*)(EXCEPTION_POINTERS *ep);

    /// Makes `filter()` the process top-level exception filter and keeps it there by hooking
    /// `SetUnhandledExceptionFilter`. Filters the game installs, before or after this call, are
    /// chained to after `report` runs. Returns false when the hook cannot be created or enabled. A
    /// second call returns true and keeps the first reporter.
    [[nodiscard]] auto install(Reporter report) -> bool;

    /// Removes the hook and hands the top-level filter back to the last one the game installed, or
    /// to none if it installed none. Does nothing when not installed.
    void uninstall();

    /// The registered top-level filter: runs the reporter unless the exception is a stack overflow
    /// or this thread is already running the reporter, then returns what the chained filter
    /// returns, or `EXCEPTION_CONTINUE_SEARCH` without one.
    auto WINAPI filter(EXCEPTION_POINTERS *ep) -> LONG;
} // namespace diagnostics::unhandled_filter
