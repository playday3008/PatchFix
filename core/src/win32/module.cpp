#include "core/win32/module.hpp"

#include <filesystem>
#include <string>
#include <utility>

#include <Windows.h>

#include "core/win32/utf8.hpp"

namespace win32::module {
    auto path(HMODULE hModule) -> std::filesystem::path {
        // Paths can exceed MAX_PATH where long paths are enabled. A result that
        // fills the buffer may be truncated, so grow until it does not.
        constexpr DWORD k_max_len = 32768;
        std::wstring    buf(MAX_PATH, L'\0');
        while (true) {
            const DWORD len =
                GetModuleFileNameW(hModule, buf.data(), static_cast<DWORD>(buf.size()));
            if (len == 0) {
                return {};
            }
            if (len < buf.size()) {
                buf.resize(len);
                return {std::move(buf)};
            }
            if (buf.size() >= k_max_len) {
                return {};
            }
            buf.resize(buf.size() * 2);
        }
    }

    auto file_name(HMODULE hModule) -> std::string {
        return utf8::from_path(path(hModule).filename());
    }
} // namespace win32::module
