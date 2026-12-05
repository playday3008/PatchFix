#pragma once

#include <cstddef>

#include <atomic>
#include <filesystem>
#include <string_view>

#include <Windows.h>

namespace logging {
    /// A log file that rotates by size, written through one Win32 handle opened for appending
    /// only, so every write lands at the end of the file whoever makes it. `write()` serves the
    /// normal logging path under the caller's lock; `append()` serves crash handlers.
    class RotatingFile {
      public:
        /// A closed file: `write()` and `append()` do nothing until `open()`.
        RotatingFile() noexcept = default;
        /// Constructs a closed file and calls `open()`.
        RotatingFile(std::filesystem::path path, std::size_t max_size, std::size_t max_files);
        RotatingFile(const RotatingFile &)                     = delete;
        RotatingFile(RotatingFile &&)                          = delete;
        auto operator=(const RotatingFile &) -> RotatingFile & = delete;
        auto operator=(RotatingFile &&) -> RotatingFile &      = delete;
        ~RotatingFile();

        /// Appends `bytes`, rotating first when they would take a non-empty file past `max_size`.
        /// Not thread-safe: the caller serializes calls, as the `spdlog` sink mutex does.
        void write(std::string_view bytes);

        /// Appends `bytes` with a single `WriteFile`, for crash handlers: safe from any thread
        /// without a lock, does not allocate and never rotates. A call racing a rotation writes to
        /// the file that was current when it started. Does nothing once closed or when the file
        /// could not be opened.
        void append(std::string_view bytes) const noexcept;

        /// Opens `path` for appending, rotating it first when it is not empty. When the existing
        /// files cannot be shifted, for instance because another process holds one without sharing
        /// delete access, `path` is truncated instead. The directory must exist. Closes the file
        /// opened before, if any. Must not run concurrently with `write()`; `append()` may.
        /// @param max_size Size in bytes past which `write()` rotates.
        /// @param max_files Rotated files kept besides `path`; 0 truncates `path` in place.
        void open(std::filesystem::path path, std::size_t max_size, std::size_t max_files);

        /// Closes the file; later `write()` and `append()` calls do nothing until `open()`.
        void close() noexcept;

        /// Name of rotated file `index` as `spdlog` names them, `dir/stem.<index>.ext`. Index 0 is
        /// `path` itself.
        [[nodiscard]] static auto rotated_name(const std::filesystem::path &path, std::size_t index)
            -> std::filesystem::path;

      private:
        /// Closes the retired handle, then `shift_or_truncate()` and `reopen()`.
        void rotate();
        /// Shifts `path` and the rotated files up by one, or truncates `path` when that fails.
        void shift_or_truncate() const;
        /// Opens `path` as the current file and retires the handle it replaces.
        void reopen();

        std::filesystem::path m_path;
        std::size_t           m_max_size  = 0;
        std::size_t           m_max_files = 0;
        std::size_t           m_size      = 0; ///< Bytes `write()` has put in the current file.
        std::atomic<HANDLE>   m_handle {nullptr};
        /// The handle `reopen()` replaced, closed at the next rotation rather than at once, so an
        /// `append()` that loaded it just before the swap still writes through a valid handle.
        HANDLE m_retired = nullptr;
    };
} // namespace logging
