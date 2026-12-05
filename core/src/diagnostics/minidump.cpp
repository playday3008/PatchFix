#include "core/diagnostics/minidump.hpp"

#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <array>
#include <atomic>
#include <filesystem>
#include <span>
#include <string_view>

#include <Windows.h>
#include <DbgHelp.h>

#include "core/logger.hpp"

#include "core/util/format.hpp"
#include "core/win32/module.hpp"
#include "core/win32/unique_handle.hpp"
#include "core/win32/utf8.hpp"

namespace diagnostics::minidump {
    namespace {
        using MiniDumpWriteDump_t = decltype(MiniDumpWriteDump);

        constexpr std::size_t k_prefix_size = 1024;
        // Room for ".YYYYMMDD_HHMMSS.mmm_<tid>.dmp" with a 10-digit thread id (35 characters).
        constexpr std::size_t k_suffix_size = 40;

        // Written by init() before the release store of g_write_dump and read only after write()'s
        // acquire load returns non-null. Moving those writes after the store is a data race.
        struct DumpPrefix {
            std::array<wchar_t, k_prefix_size> path {};
            std::size_t                        path_len = 0;
            // The prefix's file name in UTF-8, for the log line.
            std::array<char, k_prefix_size * win32::utf8::k_max_bytes_per_unit> name {};
            std::size_t                                                         name_len = 0;
        };

        constinit DumpPrefix               g_prefix {};
        std::atomic<MiniDumpWriteDump_t *> g_write_dump {nullptr};

        // MiniDumpWriteDump allocates and reads all over the process. A fault in it costs the
        // dump, not the crash report around it.
        enum class DumpResult : std::uint8_t { written, failed, faulted };

        auto write_dump_guarded(MiniDumpWriteDump_t            *fn,
                                HANDLE                          file,
                                MINIDUMP_TYPE                   type,
                                MINIDUMP_EXCEPTION_INFORMATION *mei) -> DumpResult {
            __try {
                return fn(GetCurrentProcess(),
                          GetCurrentProcessId(),
                          file,
                          type,
                          mei,
                          nullptr,
                          nullptr) != FALSE
                           ? DumpResult::written
                           : DumpResult::failed;
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return DumpResult::faulted;
            }
        }
    } // namespace

    void init(const std::filesystem::path &prefix) {
        const std::wstring_view path = prefix.native();
        if (path.size() > k_prefix_size) {
            logger::get()->warn("Minidump: dump path too long, dumps disabled");
            return;
        }
        auto *const h  = LoadLibraryA("dbghelp.dll");
        auto *const fn = h != nullptr
                             ? win32::module::proc<MiniDumpWriteDump_t>(h, "MiniDumpWriteDump")
                             : nullptr;
        if (fn == nullptr) {
            logger::get()->warn("Minidump: dbghelp.dll not available, dumps disabled");
            return;
        }
        std::ranges::copy(path, g_prefix.path.begin());
        g_prefix.path_len = path.size();
        g_prefix.name_len =
            win32::utf8::from_wide(prefix.filename().native(), g_prefix.name).size();
        g_write_dump.store(fn, std::memory_order_release);
    }

    void write(EXCEPTION_POINTERS *ep) {
        auto *fn = g_write_dump.load(std::memory_order_acquire);
        if (fn == nullptr) {
            logger::crash().warn("Minidump: not available");
            return;
        }

        SYSTEMTIME st {};
        GetLocalTime(&st);
        std::array<char, k_suffix_size> suffix_buf {};
        const auto suffix = util::format_into(suffix_buf,
                                              ".{:04}{:02}{:02}_{:02}{:02}{:02}.{:03}_{}.dmp",
                                              st.wYear,
                                              st.wMonth,
                                              st.wDay,
                                              st.wHour,
                                              st.wMinute,
                                              st.wSecond,
                                              st.wMilliseconds,
                                              GetCurrentThreadId());
        const std::string_view name {g_prefix.name.data(), g_prefix.name_len};

        // The prefix, then the ASCII suffix widened unit by unit. The buffer is zero-filled and has
        // a unit to spare, so the path keeps the terminator CreateFileW needs.
        const auto prefix = std::span {g_prefix.path}.first(g_prefix.path_len);
        std::array<wchar_t, k_prefix_size + k_suffix_size + 1> path {};
        std::ranges::copy(suffix, std::ranges::copy(prefix, path.begin()).out);

        const win32::UniqueHandle<> file(CreateFileW(path.data(),
                                                     GENERIC_WRITE,
                                                     0,
                                                     nullptr,
                                                     CREATE_NEW,
                                                     FILE_ATTRIBUTE_NORMAL,
                                                     nullptr));
        if (!file) {
            const auto error = GetLastError();
            logger::crash().warn("Minidump: failed to create {}{} (error {})", name, suffix, error);
            return;
        }

        MINIDUMP_EXCEPTION_INFORMATION mei {};
        mei.ThreadId          = GetCurrentThreadId();
        mei.ExceptionPointers = ep;
        mei.ClientPointers    = FALSE;

        // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
        auto dump_type = static_cast<MINIDUMP_TYPE>(
            static_cast<unsigned>(MiniDumpWithThreadInfo) |
            static_cast<unsigned>(MiniDumpWithIndirectlyReferencedMemory));

        const auto result =
            write_dump_guarded(fn, file.get(), dump_type, ep != nullptr ? &mei : nullptr);
        const auto error = GetLastError();

        switch (result) {
            case DumpResult::written:
                logger::crash().critical("Minidump written: {}{}", name, suffix);
                break;
            case DumpResult::failed:
                logger::crash().warn("Minidump: MiniDumpWriteDump failed (error {})", error);
                break;
            case DumpResult::faulted:
            default:
                logger::crash().warn("Minidump: MiniDumpWriteDump faulted, no dump written");
                break;
        }
    }
} // namespace diagnostics::minidump
