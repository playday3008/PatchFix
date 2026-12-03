#include "core/config/file_watcher.hpp"

#include <cstddef>

#include <array>
#include <atomic>
#include <filesystem>
#include <memory>
#include <span>
#include <stop_token>
#include <string_view>
#include <utility>
#include <version>
#if defined(__cpp_lib_start_lifetime_as) && __cpp_lib_start_lifetime_as >= 202311L
#    define START_LIFETIME_AS_AVAILABLE
#endif

#include <Windows.h>

#include "core/logger.hpp"

#include "core/config/notify_records.hpp"
#include "core/win32/unique_handle.hpp"
#include "core/win32/utf8.hpp"

namespace config {
    auto watcher() -> std::unique_ptr<FileWatcher> & {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
        static std::unique_ptr<FileWatcher> instance;
#pragma clang diagnostic pop
        return instance;
    }

    FileWatcher::FileWatcher(const std::filesystem::path &file_path, Callback on_change)
        : m_dir_path(file_path.parent_path().empty() ? std::filesystem::path(".")
                                                     : file_path.parent_path()),
          m_file_name(file_path.filename()),
          m_on_change(std::move(on_change)),
          m_thread([this](const std::stop_token &token) -> void { watch_loop(token); }) {}

    void FileWatcher::stop() {
        m_stopping.store(true, std::memory_order_release);
        m_thread.request_stop();
    }

    void FileWatcher::watch_loop(const std::stop_token &token) {
        logger::get()->trace("FileWatcher: opening directory {}",
                             win32::utf8::from_path(m_dir_path));
        const win32::UniqueHandle<> dir_handle(
            CreateFileW(m_dir_path.c_str(),
                        FILE_LIST_DIRECTORY,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        nullptr,
                        OPEN_EXISTING,
                        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED,
                        nullptr));
        if (!dir_handle) {
            logger::get()->warn("FileWatcher: failed to open directory");
            return;
        }

        win32::UniqueHandle<win32::NullInvalid> stop_event(
            CreateEventA(nullptr, TRUE, FALSE, nullptr));
        const std::stop_callback on_stop(token, [&] -> void { SetEvent(stop_event.get()); });

        alignas(DWORD) std::array<std::byte, 4096> buffer {};
        OVERLAPPED                                 overlapped {};

        const win32::UniqueHandle<win32::NullInvalid> event_handle(
            CreateEventA(nullptr, TRUE, FALSE, nullptr));
        overlapped.hEvent = event_handle.get();

        while (!token.stop_requested()) {
            ResetEvent(overlapped.hEvent);
            const BOOL ok = ReadDirectoryChangesW(dir_handle.get(),
                                                  buffer.data(),
                                                  static_cast<DWORD>(buffer.size()),
                                                  FALSE,
                                                  FILE_NOTIFY_CHANGE_LAST_WRITE,
                                                  nullptr,
                                                  &overlapped,
                                                  nullptr);
            if (ok == FALSE) {
                logger::get()->warn("FileWatcher: ReadDirectoryChangesW failed");
                break;
            }

            std::array  events = {overlapped.hEvent, stop_event.get()};
            const DWORD wait   = WaitForMultipleObjects(2, events.data(), FALSE, INFINITE);
            if (wait == WAIT_FAILED) {
                logger::get()->warn("FileWatcher: wait failed, hot-reload stopped");
                break;
            }
            if (wait != WAIT_OBJECT_0) {
                break;
            }

            DWORD bytes_returned = 0;
            if (GetOverlappedResult(dir_handle.get(), &overlapped, &bytes_returned, FALSE) ==
                FALSE) {
                continue;
            }
            if (bytes_returned == 0) {
                continue;
            }

            if (detail::records_name_file(std::span(buffer).first(bytes_returned), m_file_name)) {
                // Coalesce the burst of writes an editor makes when saving. Waiting on
                // the stop event rather than sleeping keeps shutdown prompt and stops
                // us from running the callback on the way out.
                constexpr DWORD k_debounce_ms = 100;
                if (WaitForSingleObject(stop_event.get(), k_debounce_ms) == WAIT_OBJECT_0) {
                    return;
                }
                if (m_stopping.load(std::memory_order_acquire)) {
                    return;
                }
                m_on_change();
            }
        }
    }

    auto detail::records_name_file(std::span<const std::byte>   records,
                                   const std::filesystem::path &file_name) -> bool {
        // Offsets come from the kernel, but every record is still bounds-checked against
        // `records`, the bytes ReadDirectoryChangesW actually wrote. The checks compare against
        // the bytes left rather than add to `offset`, which a 32-bit size_t would wrap.
        const std::wstring_view wanted = file_name.native();
        std::size_t             offset = 0;
        while (records.size() - offset >= sizeof(FILE_NOTIFY_INFORMATION)) {
            const auto  rest   = records.subspan(offset);
            const auto &record = rest.front();
#ifdef START_LIFETIME_AS_AVAILABLE
            const auto *info = std::start_lifetime_as<const FILE_NOTIFY_INFORMATION>(&record);
#else
            const auto *info = reinterpret_cast<const FILE_NOTIFY_INFORMATION *>(&record);
#endif

            if (info->FileNameLength > rest.size() - offsetof(FILE_NOTIFY_INFORMATION, FileName)) {
                logger::get()->warn("FileWatcher: truncated change record, ignoring");
                return false;
            }

            try {
                const std::wstring_view name(static_cast<LPCWCH>(info->FileName),
                                             info->FileNameLength / sizeof(WCHAR));
                if (CompareStringOrdinal(name.data(),
                                         static_cast<int>(name.size()),
                                         wanted.data(),
                                         static_cast<int>(wanted.size()),
                                         TRUE) == CSTR_EQUAL) {
                    logger::get()->trace("FileWatcher: change detected for {}",
                                         win32::utf8::from_wide(name.data(),
                                                                static_cast<int>(name.size())));
                    return true;
                }
            } catch (const std::exception &e) {
                logger::get()->warn("FileWatcher: from_wide failed: {}", e.what());
                return false;
            }

            if (info->NextEntryOffset == 0 || info->NextEntryOffset >= rest.size()) {
                return false;
            }
            offset += info->NextEntryOffset;
        }
        return false;
    }

} // namespace config
