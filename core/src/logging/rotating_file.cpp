#include "core/logging/rotating_file.hpp"

#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>

#include <Windows.h>

#include <spdlog/sinks/rotating_file_sink.h>

#include "core/win32/unique_handle.hpp"

namespace logging {
    namespace {
        // A file that keeps failing to rotate is truncated once `write()` would take it past this
        // many times `max_size`.
        constexpr std::size_t k_size_cap_factor = 4;

        auto open_append(const std::filesystem::path &path) -> HANDLE {
            auto *const file = CreateFileW(path.c_str(),
                                           FILE_APPEND_DATA,
                                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                           nullptr,
                                           OPEN_ALWAYS,
                                           FILE_ATTRIBUTE_NORMAL,
                                           nullptr);
            return file == INVALID_HANDLE_VALUE ? nullptr : file;
        }

        // Works while another handle has the file open, as long as that one shares write access.
        void truncate(const std::filesystem::path &path) {
            const win32::UniqueHandle<> file(
                CreateFileW(path.c_str(),
                            GENERIC_WRITE,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            nullptr,
                            TRUNCATE_EXISTING,
                            FILE_ATTRIBUTE_NORMAL,
                            nullptr));
        }

        // Name of rotated file `index`, as spdlog names it; index 0 is `path` itself.
        auto rotated_name(const std::filesystem::path &path, std::size_t index) -> std::wstring {
            return spdlog::sinks::rotating_file_sink_st::calc_filename(path.native(), index);
        }

        // Size of the file at `path`, or 0 when it does not exist.
        auto size_on_disk(const std::filesystem::path &path) -> std::size_t {
            WIN32_FILE_ATTRIBUTE_DATA data {};
            if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data) == FALSE) {
                return 0;
            }
            return static_cast<std::size_t>((std::uint64_t {data.nFileSizeHigh} << 32U) |
                                            data.nFileSizeLow);
        }

        void write_all(HANDLE file, std::string_view bytes) noexcept {
            DWORD written = 0;
            WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr);
        }
    } // namespace

    RotatingFile::RotatingFile(std::filesystem::path path,
                               std::size_t           max_size,
                               std::size_t           max_files) {
        open(std::move(path), max_size, max_files);
    }

    RotatingFile::~RotatingFile() {
        close();
    }

    void RotatingFile::write(std::string_view bytes) {
        // Also keeps a closed file from rotating and opening itself again.
        if (m_handle.load(std::memory_order_acquire) == nullptr) {
            return;
        }
        if (m_size > 0 && m_size + bytes.size() > m_next_rotation) {
            rotate(m_size + bytes.size() > k_size_cap_factor * m_max_size);
        }
        auto *const file = m_handle.load(std::memory_order_acquire);
        if (file == nullptr) {
            return;
        }
        write_all(file, bytes);
        m_size += bytes.size();
    }

    void RotatingFile::append(std::string_view bytes) const noexcept {
        if (auto *const file = m_handle.load(std::memory_order_acquire)) {
            write_all(file, bytes);
        }
    }

    void RotatingFile::open(std::filesystem::path path,
                            std::size_t           max_size,
                            std::size_t           max_files) {
        close();
        m_path      = std::move(path);
        m_max_size  = max_size;
        m_max_files = max_files;
        if (size_on_disk(m_path) > 0) {
            rotate(true);
        } else {
            reopen();
        }
    }

    void RotatingFile::close() noexcept {
        if (auto *const file = m_handle.exchange(nullptr, std::memory_order_acq_rel)) {
            CloseHandle(file);
        }
        m_retired.reset();
    }

    void RotatingFile::rotate(const bool truncate_on_failure) {
        // Windows refuses to rename onto a file that is still open, and the retired handle is open
        // on the first rotated file.
        m_retired.reset();
        if (m_max_files == 0) {
            truncate(m_path);
        } else if (!shift()) {
            if (!truncate_on_failure) {
                // Retrying on every write would stall each logging thread on the renames and their
                // retry sleep.
                m_next_rotation = std::min(m_size + m_max_size, k_size_cap_factor * m_max_size);
                return;
            }
            truncate(m_path);
        }
        reopen();
    }

    auto RotatingFile::shift() const -> bool {
        bool shifted = true;
        for (auto i = m_max_files; shifted && i > 0; --i) {
            const auto src = rotated_name(m_path, i - 1);
            if (GetFileAttributesW(src.c_str()) == INVALID_FILE_ATTRIBUTES) {
                continue;
            }
            // The current file is open here, which the rename allows because every handle on it
            // shares delete access. One retry, as spdlog does, for a scanner holding a file.
            const auto dst = rotated_name(m_path, i);
            shifted = MoveFileExW(src.c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING) != FALSE;
            if (!shifted) {
                Sleep(100);
                shifted = MoveFileExW(src.c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING) != FALSE;
            }
        }
        return shifted;
    }

    void RotatingFile::reopen() {
        auto *const fresh    = open_append(m_path);
        auto *const replaced = m_handle.exchange(fresh, std::memory_order_acq_rel);
        m_retired            = win32::UniqueHandle<win32::NullInvalid>(replaced);
        m_size               = size_on_disk(m_path);
        m_next_rotation      = m_max_size;
    }
} // namespace logging
