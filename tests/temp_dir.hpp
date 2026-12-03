#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>

#include <Windows.h>

namespace test {
    /// A fresh directory under the temp path, removed with everything in it on destruction. The
    /// name is `prefix`, the process id and the first counter value whose directory did not exist
    /// yet, so no two live instances ever share a directory.
    class TempDir {
      public:
        explicit TempDir(std::wstring_view prefix) : m_path(create_unique(prefix)) {}
        TempDir(const TempDir &)                     = delete;
        TempDir(TempDir &&)                          = delete;
        auto operator=(const TempDir &) -> TempDir & = delete;
        auto operator=(TempDir &&) -> TempDir &      = delete;
        ~TempDir() {
            std::error_code ignored;
            std::filesystem::remove_all(m_path, ignored);
        }

        [[nodiscard]] auto path() const -> const std::filesystem::path & { return m_path; }

      private:
        static auto create_unique(std::wstring_view prefix) -> std::filesystem::path {
            const auto base =
                std::filesystem::temp_directory_path() /
                (std::wstring(prefix) + L" " + std::to_wstring(GetCurrentProcessId()));
            for (unsigned i = 0;; ++i) {
                auto candidate = base;
                candidate += L"-" + std::to_wstring(i);
                if (std::filesystem::create_directory(candidate)) {
                    return candidate;
                }
            }
        }

        std::filesystem::path m_path;
    };
} // namespace test
