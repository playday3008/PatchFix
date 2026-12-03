#pragma once

#include <cstddef>

#include <filesystem>
#include <memory>
#include <source_location>
#include <string_view>

#include <spdlog/spdlog.h>

/// Process-wide front end over `spdlog`. Every named logger writes to one rotating log file and to
/// the debugger output.
///
/// Logging is safe at any time: before `init()` and after `shutdown()`, `get()` and `crash()`
/// return a logger that discards everything.
class logger {
  public:
    /// Helpers for `get()`'s default argument. A struct because a namespace cannot nest in a class.
    struct detail {
        /// Derives a logger name from a source path: the parent directory and the file stem, so
        /// `.../hooks/fov_scale.cpp` becomes `hooks/fov_scale`. A path with no directory yields the
        /// stem alone. The result is a view into `filepath`.
        static consteval auto extract_logger_name(const char *filepath) -> std::string_view;
    };

    /// Opens the log file and creates the shared sinks. Does nothing if already initialized.
    ///
    /// The previous file is rotated on open. If rotating fails, for instance because an earlier
    /// process still holds the file, it is truncated and opened without rotating.
    ///
    /// @param path Log file to write.
    /// @param maxSize Size in bytes at which the file rotates.
    /// @param maxFiles Number of rotated files kept besides the current one.
    static void init(const std::filesystem::path &path,
                     std::size_t                  maxSize  = 1ULL * 1024 * 1024,
                     std::size_t                  maxFiles = 3ULL);

    /// Flushes every logger and shuts `spdlog` down. Later `get()` calls return the discarding
    /// logger until `init()` runs again.
    static void shutdown();

    /// Returns the logger for `name`, creating it on first use. Thread-safe.
    ///
    /// Path separators in `name` are shown as dots in each line. The default name is the calling
    /// file's parent directory and stem, see `detail::extract_logger_name()`.
    static auto get(std::string_view name =
                        detail::extract_logger_name(std::source_location::current().file_name()))
        -> std::shared_ptr<spdlog::logger>;

    /// Returns the `crash` logger that `init()` creates, or the discarding logger before `init()`
    /// and after `shutdown()`. Meant for exception filters and handlers: no lock and no name
    /// lookup, unlike `get()`, though writing a message still allocates.
    static auto crash() -> spdlog::logger &;

    /// Appends `message` to the log file as one `crash` line at `critical` level, laid out like
    /// the lines `spdlog` writes. Bypasses `spdlog` for a vectored exception handler running on a
    /// corrupt heap: no allocation and no `spdlog` lock, at the cost of not flushing output that
    /// `spdlog` still buffers, which then lands after this line. The line, prefix included, is cut
    /// at 510 bytes before the line ending.
    /// Does nothing before `init()`, after `shutdown()`, or when the log file could not be opened.
    static void write_crash_line(std::string_view message);

    logger(const logger &)                     = delete;
    logger(logger &&)                          = delete;
    auto operator=(const logger &) -> logger & = delete;
    auto operator=(logger &&) -> logger &      = delete;

    /// Flushes every named logger and shuts `spdlog` down, swallowing any exception. Runs from
    /// `shutdown()`, or at process exit when that never ran.
    ~logger();

  private:
    /// Creates the rotating file sink and the debugger-output sink. Only `init()` constructs a
    /// logger, see there for the parameters and the rotation fallback.
    logger(const std::filesystem::path &path, std::size_t maxSize, std::size_t maxFiles);

    /// The shared sinks, the name-to-logger map and the mutex guarding that map.
    struct Impl;
    std::unique_ptr<Impl> m; ///< Owned state, set by the constructor and never null afterwards.
};

consteval auto logger::detail::extract_logger_name(const char *filepath) -> std::string_view {
    const std::string_view path(filepath);

    auto        last_sep   = path.find_last_of("/\\");
    std::size_t stem_begin = (last_sep != std::string_view::npos) ? last_sep + 1 : 0;

    auto        dot      = path.rfind('.');
    std::size_t stem_end = (dot != std::string_view::npos && dot >= stem_begin) ? dot : path.size();

    if (last_sep != std::string_view::npos && last_sep > 0) {
        auto        prev_sep     = path.find_last_of("/\\", last_sep - 1);
        std::size_t parent_begin = (prev_sep != std::string_view::npos) ? prev_sep + 1 : 0;
        return path.substr(parent_begin, stem_end - parent_begin);
    }

    return path.substr(stem_begin, stem_end - stem_begin);
}
