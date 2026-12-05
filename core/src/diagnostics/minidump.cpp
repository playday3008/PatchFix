#include "core/diagnostics/minidump.hpp"

#include <cstddef>
#include <cstdint>

#include <array>
#include <atomic>
#include <format>
#include <span>
#include <string_view>
#include <utility>

#include <Windows.h>
#include <DbgHelp.h>

#include "core/logger.hpp"

#include "core/win32/module.hpp"
#include "core/win32/utf8.hpp"

namespace diagnostics::minidump {
    namespace {
        using MiniDumpWriteDump_t = decltype(MiniDumpWriteDump);

        std::atomic<MiniDumpWriteDump_t *> g_write_dump {nullptr};

        constexpr std::size_t k_path_size = 1024;

        // <plugin dir>\<plugin name>.<timestamp>.dmp, or patchfix_crash.<timestamp>.dmp in the
        // working directory when the plugin's own path is unavailable. Built in `out` rather than
        // on the heap, since a crash handler calls this. Empty when the path does not fit.
        auto build_dump_path(std::span<wchar_t, k_path_size> out) -> std::wstring_view {
            std::array<wchar_t, k_path_size> self_path {};
            std::wstring_view                stem = L"patchfix_crash";
            HMODULE                          self = nullptr;
            if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                       GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                   reinterpret_cast<LPCWSTR>(&build_dump_path),
                                   &self) != FALSE) {
                const DWORD len = GetModuleFileNameW(self, self_path.data(), k_path_size);
                if (len > 0 && len < k_path_size) {
                    const std::wstring_view full {self_path.data(), len};
                    const auto              name_start = full.find_last_of(L"\\/") + 1;
                    const auto              dot        = full.rfind(L'.');
                    stem = dot != std::wstring_view::npos && dot > name_start ? full.substr(0, dot)
                                                                              : full;
                }
            }

            SYSTEMTIME st {};
            GetLocalTime(&st);
            // One unit stays free for the terminator CreateFileW needs.
            const auto result = std::format_to_n(out.data(),
                                                 static_cast<std::ptrdiff_t>(out.size() - 1),
                                                 L"{}.{:04}{:02}{:02}_{:02}{:02}{:02}.dmp",
                                                 stem,
                                                 st.wYear,
                                                 st.wMonth,
                                                 st.wDay,
                                                 st.wHour,
                                                 st.wMinute,
                                                 st.wSecond);
            if (std::cmp_greater_equal(result.size, out.size())) {
                return {};
            }
            *result.out = L'\0';
            return {out.data(), result.out};
        }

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

    void init() {
        auto *h = LoadLibraryA("dbghelp.dll");
        if (h == nullptr) {
            return;
        }
        g_write_dump.store(win32::module::proc<MiniDumpWriteDump_t>(h, "MiniDumpWriteDump"),
                           std::memory_order_release);
    }

    void write(EXCEPTION_POINTERS *ep) {
        auto *fn = g_write_dump.load(std::memory_order_acquire);
        if (fn == nullptr) {
            logger::crash().warn("Minidump: dbghelp.dll not available");
            return;
        }

        std::array<wchar_t, k_path_size> path_buf {};
        const auto                       dump_path = build_dump_path(path_buf);
        if (dump_path.empty()) {
            logger::crash().warn("Minidump: dump path too long");
            return;
        }
        // A UTF-16 unit takes at most three UTF-8 bytes.
        std::array<char, k_path_size * 3> name_buf {};
        const auto                        dump_name = win32::utf8::from_wide(dump_path, name_buf);

        // build_dump_path() terminated the path in path_buf.
        auto *const hFile = CreateFileW(path_buf.data(),
                                        GENERIC_WRITE,
                                        0,
                                        nullptr,
                                        CREATE_ALWAYS,
                                        FILE_ATTRIBUTE_NORMAL,
                                        nullptr);
        if (hFile == INVALID_HANDLE_VALUE) {
            logger::crash().warn("Minidump: failed to create {}", dump_name);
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

        const auto result = write_dump_guarded(fn, hFile, dump_type, &mei);
        const auto error  = GetLastError();
        CloseHandle(hFile);

        switch (result) {
            case DumpResult::written:
                logger::crash().critical("Minidump written: {}", dump_name);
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
