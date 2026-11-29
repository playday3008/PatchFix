#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace diagnostics::crash_journal {
    /// What the previous session's journal recorded.
    struct State {
        bool                     clean {};     ///< It exited normally, or left no journal.
        std::vector<std::string> hooks_active; ///< Hooks it installed, in install order.
        std::string              timestamp;    ///< Its start, `YYYY-MM-DDTHH:MM:SS` in UTC.
    };

    /// Opens or creates the journal at `path` without truncating it, so `read_previous()` still
    /// sees the last session. Writes go straight to disk. If the file cannot be opened, every write
    /// is a no-op. Not thread-safe, like the rest of this namespace.
    void open(const std::filesystem::path &path);

    /// Truncates the journal and starts this session's record.
    void write_session_start();

    /// Appends `hook_name` to this session's installed hooks, which the next session reads back as
    /// `State::hooks_active`.
    void write_hook_installed(std::string_view hook_name);

    /// Records the time startup finished. `read_previous()` does not report it; the line only helps
    /// someone reading the journal by hand.
    void write_init_complete();

    /// Marks this session as having exited normally.
    void write_session_clean();

    /// Parses the journal as `open()` found it, unless `write_session_start()` already truncated
    /// it. A missing, empty or over-4-KiB file counts as clean; before `open()` the result is a
    /// default, unclean `State`.
    auto read_previous() -> State;

    /// Closes the journal file. Later writes are no-ops, while `read_previous()` still reads the
    /// path `open()` was given.
    void close();
} // namespace diagnostics::crash_journal
