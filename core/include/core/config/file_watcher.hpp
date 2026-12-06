#pragma once

#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <stop_token>
#include <thread>

namespace config {
    /// Calls back on a background thread when one file is written, for INI hot-reload.
    ///
    /// After a change it waits 100 ms before calling, so the callback usually sees the finished
    /// file. Writes that land during that wait are reported again afterwards, so one save can
    /// produce more than one call. Writes to the file and renames onto it are reported, so saves
    /// that write a temporary file and rename it over the original are seen too.
    class FileWatcher {
      public:
        /// Called on the watcher thread with no arguments. Move-only, so it may capture move-only
        /// state.
        using Callback = std::move_only_function<void()>;

        /// Starts the watcher thread immediately. If the directory cannot be opened, the thread
        /// logs a warning and exits, and `on_change` is never called.
        FileWatcher(const std::filesystem::path &file_path, Callback on_change);

        /// Stops the watcher thread and joins it, waiting out a running callback. Must not run
        /// under the loader lock; see `stop()`.
        ~FileWatcher() = default;

        FileWatcher(const FileWatcher &)                     = delete;
        FileWatcher(FileWatcher &&)                          = delete;
        auto operator=(const FileWatcher &) -> FileWatcher & = delete;
        auto operator=(FileWatcher &&) -> FileWatcher &      = delete;

        /// Asks the watch loop to exit without waiting for it. Joining is not safe from
        /// `DllMain`, where the loader lock the watch loop may need is already held, so the caller
        /// there leaks the object instead of destroying it. A callback that is already running, or
        /// that passed the loop's last stop check, still runs to completion.
        void stop();

      private:
        /// Body of `m_thread`: waits for write and rename notifications in `m_dir_path` and calls
        /// `m_on_change` after the debounce when `detail::records_name_file()` matches
        /// `m_file_name`. Returns on a stop request, or with a warning when opening the directory,
        /// `ReadDirectoryChangesW` or the wait fails.
        void watch_loop(const std::stop_token &token);

        /// Directory handed to `ReadDirectoryChangesW`, `.` when the file path has no parent.
        std::filesystem::path m_dir_path;
        /// File name alone, compared against the name in each change record.
        std::filesystem::path m_file_name;
        /// Run on `m_thread` once per debounced change to `m_file_name`.
        Callback m_on_change;
        /// Set by `stop()` and checked after the debounce, so a stopped watcher stops calling back.
        std::atomic<bool> m_stopping {false};
        /// Runs `watch_loop()`. Declared last, so it starts after the members above are set and is
        /// stopped and joined before they are destroyed.
        std::jthread m_thread;
    };

    /// Process-wide slot for the plugin's INI watcher. It stays empty until `games::run()` has
    /// installed the hooks, and `DllMain` stops and leaks the watcher on detach.
    auto watcher() -> std::unique_ptr<FileWatcher> &;
} // namespace config
