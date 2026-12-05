#include <clocale>
#include <cstddef>
#include <cstdint>

#include <array>
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>

#include <Windows.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "core/diagnostics/stack_walker.hpp"
#include "core/win32/module.hpp"
#include "core/win32/utf8.hpp"

namespace {
    // Removes the directory when destroyed, including after a failed setup.
    struct DirGuard {
        std::filesystem::path dir;

        explicit DirGuard(std::filesystem::path d) : dir(std::move(d)) {
            std::filesystem::create_directories(dir);
        }
        DirGuard(const DirGuard &)                     = delete;
        DirGuard(DirGuard &&)                          = delete;
        auto operator=(const DirGuard &) -> DirGuard & = delete;
        auto operator=(DirGuard &&) -> DirGuard &      = delete;
        ~DirGuard() {
            std::error_code ignored;
            std::filesystem::remove_all(dir, ignored);
        }
    };

    auto copy_self_to(std::filesystem::path target) -> std::filesystem::path {
        std::filesystem::copy_file(win32::module::path(nullptr),
                                   target,
                                   std::filesystem::copy_options::overwrite_existing);
        return target;
    }

    // Copies this test executable into `dir` and maps it as a module, so
    // GetModuleFileNameW reports a path inside `dir`. The copy's imports are
    // not resolved and its entry point does not run.
    struct ModuleCopy {
        DirGuard              guard;
        std::filesystem::path path;
        HMODULE               module = nullptr;

        explicit ModuleCopy(const std::filesystem::path &dir, const wchar_t *name = L"copy.exe")
            : guard(dir),
              path(copy_self_to(dir / name)),
              module(LoadLibraryExW(path.c_str(), nullptr, DONT_RESOLVE_DLL_REFERENCES)) {}

        ModuleCopy(const ModuleCopy &)                     = delete;
        ModuleCopy(ModuleCopy &&)                          = delete;
        auto operator=(const ModuleCopy &) -> ModuleCopy & = delete;
        auto operator=(ModuleCopy &&) -> ModuleCopy &      = delete;

        ~ModuleCopy() {
            if (module != nullptr) {
                FreeLibrary(module);
            }
        }
    };

    // Restores the "C" locale the process starts with.
    struct LocaleGuard {
        LocaleGuard()                                        = default;
        LocaleGuard(const LocaleGuard &)                     = delete;
        LocaleGuard(LocaleGuard &&)                          = delete;
        auto operator=(const LocaleGuard &) -> LocaleGuard & = delete;
        auto operator=(LocaleGuard &&) -> LocaleGuard &      = delete;
        ~LocaleGuard() { std::setlocale(LC_ALL, "C"); }
    };
} // namespace

// The MSVC STL converts narrow paths through UTF-8 under a UTF-8 C runtime
// locale and through the system ANSI code page under any other, so these two
// locales cover both conversions. The directory mixes Cyrillic and Japanese,
// which no single-byte or DBCS ANSI code page holds; a system set to the UTF-8
// ANSI code page would not catch a narrow round trip.
TEST_CASE("module::path keeps a non-ASCII directory under both narrow path conversions",
          "[win32][path]") {
    const char *const locale = GENERATE("C", ".UTF8");
    const auto        dir    = std::filesystem::temp_directory_path() /
                               (L"PatchFix Тест テスト " + std::to_wstring(GetCurrentProcessId()));

    const ModuleCopy copy(dir);
    REQUIRE(copy.module != nullptr);

    const LocaleGuard guard;
    REQUIRE(std::setlocale(LC_ALL, locale) != nullptr);

    const auto path = win32::module::path(copy.module);
    CHECK(path.native() == copy.path.native());
    CHECK(std::filesystem::exists(path));
}

TEST_CASE("module::path returns a path longer than MAX_PATH whole", "[win32][path]") {
    // \\?\ lifts the MAX_PATH limit for the file APIs and the loader.
    auto dir = std::filesystem::path(L"\\\\?\\" + std::filesystem::temp_directory_path().native()) /
               (L"PatchFix long " + std::to_wstring(GetCurrentProcessId()));
    const auto root = dir;
    while (dir.native().size() < 2 * std::size_t {MAX_PATH}) {
        dir /= std::wstring(60, L'd');
    }

    const DirGuard   root_guard(root);
    const ModuleCopy copy(dir);
    REQUIRE(copy.module != nullptr);

    const auto path = win32::module::path(copy.module);
    CHECK(path.native().size() > MAX_PATH);
    CHECK(path.filename() == L"copy.exe");
    CHECK(path.parent_path().filename() == dir.filename());
}

TEST_CASE("module::base_name gives the file name of the executable", "[win32][path]") {
    std::array<char, 128> buf {};
    CHECK(std::string {win32::module::base_name(nullptr, buf)} ==
          win32::utf8::from_path(win32::module::path(nullptr).filename()));
}

TEST_CASE("module::base_name converts a non-ASCII file name to UTF-8", "[win32][path]") {
    const auto       dir = std::filesystem::temp_directory_path() /
                           (L"PatchFix base name " + std::to_wstring(GetCurrentProcessId()));
    const ModuleCopy copy(dir, L"Тест テスト.exe");
    REQUIRE(copy.module != nullptr);

    std::array<char, 128> buf {};
    CHECK(std::string {win32::module::base_name(copy.module, buf)} ==
          "\xD0\xA2\xD0\xB5\xD1\x81\xD1\x82 \xE3\x83\x86\xE3\x82\xB9\xE3\x83\x88.exe");
}

TEST_CASE("module::base_name is empty when the name does not fit the buffer", "[win32][path]") {
    std::array<char, 4> small {};
    CHECK(win32::module::base_name(nullptr, small).empty());
    CHECK(win32::module::base_name(nullptr, {}).empty());
}

TEST_CASE("resolve_modules names the module, or leaves a name that does not fit empty",
          "[win32][path]") {
    const auto       dir       = std::filesystem::temp_directory_path() /
                                 (L"PatchFix frame name " + std::to_wstring(GetCurrentProcessId()));
    const auto       long_name = std::wstring(diagnostics::k_max_module_name_len, L'm') + L".exe";
    const ModuleCopy fits(dir / L"fits");
    const ModuleCopy too_long(dir / L"long", long_name.c_str());
    REQUIRE(fits.module != nullptr);
    REQUIRE(too_long.module != nullptr);

    std::array<diagnostics::StackFrame, 2> frames {};
    frames.front().address = reinterpret_cast<std::uintptr_t>(fits.module);
    frames.back().address  = reinterpret_cast<std::uintptr_t>(too_long.module);
    diagnostics::resolve_modules(frames);

    CHECK(std::string {frames.front().module_name.data()} == "copy.exe");
    CHECK(frames.back().module_base == reinterpret_cast<std::uintptr_t>(too_long.module));
    CHECK(std::string {frames.back().module_name.data()}.empty());
}
