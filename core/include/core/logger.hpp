#pragma once

#include <cstddef>

#include <array>
#include <filesystem>
#include <format>
#include <memory>
#include <source_location>
#include <span>
#include <string_view>
#include <utility>

#include <spdlog/logger.h>

#include "core/util/format.hpp"

namespace logging {
    class RotatingFile;
} // namespace logging

/// Process-wide front end over `spdlog`. Every named logger writes to one rotating log file and to
/// the debugger output.
///
/// Logging is safe at any time: before `init()` and after `shutdown()`, `get()` returns a logger
/// that discards everything and `crash()` writes nothing.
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

    /// Destroys every logger, shuts `spdlog` down and closes the log file. Later `get()` calls
    /// return the discarding logger and `crash()` writes nothing until `init()` runs again.
    static void shutdown();

    /// Returns the logger for `name`, creating it on first use. Thread-safe.
    ///
    /// Path separators in `name` are shown as dots in each line. The default name is the calling
    /// file's parent directory and stem, see `detail::extract_logger_name()`.
    static auto get(std::string_view name =
                        detail::extract_logger_name(std::source_location::current().file_name()))
        -> std::shared_ptr<spdlog::logger>;

    /// Heap-free writer for crash handlers, returned by `crash()`. Each call formats one line on
    /// the stack, laid out like the lines `spdlog` writes under the name `crash`, and appends it
    /// to the log file with a single write. No allocation and no `spdlog` lock, so it works on a
    /// corrupt heap. The line, prefix included, is cut at 510 bytes before the line ending.
    /// Writes nothing before `init()`, after `shutdown()`, or when the log file could not be
    /// opened.
    class CrashLog {
      public:
        /// Size of one crash line in bytes, prefix and line ending included. A caller buffer of
        /// this size never truncates text before the line itself does.
        static constexpr std::size_t k_line_size = 512;

        /// Writes one line at `critical` level.
        template<typename... Args>
        void critical(std::format_string<Args...> fmt, Args &&...args) const {
            write(spdlog::level::critical, fmt, std::forward<Args>(args)...);
        }

        /// Writes one line at `warning` level.
        template<typename... Args>
        void warn(std::format_string<Args...> fmt, Args &&...args) const {
            write(spdlog::level::warn, fmt, std::forward<Args>(args)...);
        }

      private:
        /// Room for the prefix and message, leaving the line ending its bytes.
        static constexpr std::size_t k_text_size =
            k_line_size - std::string_view {SPDLOG_EOL}.size();

        template<typename... Args>
        static void write(spdlog::level::level_enum   level,
                          std::format_string<Args...> fmt,
                          Args &&...args) {
            std::array<char, k_line_size> line {};
            const auto                    prefix = format_prefix(line, level);
            const auto                    body =
                util::format_into(std::span {line}.first<k_text_size>().subspan(prefix),
                                  fmt,
                                  std::forward<Args>(args)...);
            emit(line, prefix + body.size());
        }

        /// Writes the timestamp, name and `level` prefix, laid out like the pattern `get()`'s
        /// loggers use and with the level named as `spdlog` names it, at the start of `line`.
        /// Returns its length.
        static auto format_prefix(std::span<char, k_line_size> line,
                                  spdlog::level::level_enum    level) -> std::size_t;

        /// Puts the line ending after the first `length` bytes of `line` and appends them to the
        /// log file. Does nothing when no log file is open.
        static void emit(std::span<char, k_line_size> line, std::size_t length);
    };

    /// Returns the heap-free crash writer. Meant for exception filters and handlers.
    static auto crash() -> CrashLog;

    logger(const logger &)                     = delete;
    logger(logger &&)                          = delete;
    auto operator=(const logger &) -> logger & = delete;
    auto operator=(logger &&) -> logger &      = delete;

    /// Shuts `spdlog` down, swallowing any exception. Runs only from `shutdown()`: the instance
    /// is never destroyed at process exit, when other threads may have died holding its locks.
    ~logger();

  private:
    /// Creates the sink writing to `file` and the debugger-output sink. Only `init()` constructs
    /// a logger, after opening `file`.
    explicit logger(logging::RotatingFile &file);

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
