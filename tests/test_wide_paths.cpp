#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "core/logger.hpp"

#include "core/config/file_watcher.hpp"
#include "core/diagnostics/crash_journal.hpp"

#include "temp_dir.hpp"

using Catch::Matchers::ContainsSubstring;

// Each component below opens its file by a path built under a directory whose name mixes
// Cyrillic and Japanese, which no single-byte or DBCS ANSI code page holds. Any narrow
// conversion on the way to the Win32 call would lose those characters under the default "C"
// locale and miss the directory.
namespace {
    constexpr auto k_dir_prefix = L"PatchFix Тест テスト";
} // namespace

// logger::init is a process-wide singleton, but shutdown() resets it, so init can be tested
// directly as long as nothing else in the process holds it.
TEST_CASE("logger writes and rotates its file in a non-ASCII directory", "[logger][path]") {
    const test::TempDir dir(k_dir_prefix);
    const auto          file = dir.path() / L"PatchFix.log";
    std::ofstream(file) << "previous session\n";

    logger::init(file);
    logger::get("test")->info("wide path marker");
    logger::shutdown();

    CHECK_THAT(test::read_file(file), ContainsSubstring("wide path marker"));
    CHECK_THAT(test::read_file(dir.path() / L"PatchFix.1.log"),
               ContainsSubstring("previous session"));
}

TEST_CASE("crash journal writes and reads back its file in a non-ASCII directory",
          "[crash_journal][path]") {
    const test::TempDir dir(k_dir_prefix);
    const auto          file = dir.path() / L"PatchFix.journal";

    diagnostics::crash_journal::open(file);
    diagnostics::crash_journal::write_session_start();
    diagnostics::crash_journal::write_hook_installed("WideHook");
    diagnostics::crash_journal::close();
    REQUIRE(std::filesystem::exists(file));

    diagnostics::crash_journal::open(file);
    const auto previous = diagnostics::crash_journal::read_previous();
    diagnostics::crash_journal::close();

    CHECK_FALSE(previous.clean);
    CHECK(previous.hooks_active == std::vector<std::string> {"WideHook"});
}

TEST_CASE("FileWatcher reports a write to a file in a non-ASCII directory",
          "[config][watcher][path]") {
    const test::TempDir dir(k_dir_prefix);
    const auto          file = dir.path() / L"PatchFix.ini";
    std::ofstream(file) << "[Hooks]\n";

    std::mutex              mutex;
    std::condition_variable changed;
    bool                    fired = false;

    const config::FileWatcher watcher(file, [&] -> void {
        const std::scoped_lock<std::mutex> lock(mutex);
        fired = true;
        changed.notify_all();
    });

    // The watcher thread may not have armed ReadDirectoryChangesW yet, so keep writing until it
    // reports one of the writes or the deadline passes.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    std::unique_lock<std::mutex> lock(mutex);
    while (!fired && std::chrono::steady_clock::now() < deadline) {
        lock.unlock();
        std::ofstream(file, std::ios::app) << "; touched\n";
        lock.lock();
        changed.wait_for(lock, std::chrono::milliseconds(250), [&] -> bool { return fired; });
    }
    CHECK(fired);
}

TEST_CASE("FileWatcher reports a save that renames a new file over its file",
          "[config][watcher][path]") {
    const test::TempDir dir(k_dir_prefix);
    const auto          file  = dir.path() / L"PatchFix.ini";
    const auto          saved = dir.path() / L"PatchFix.ini.tmp";
    std::ofstream(file) << "[Hooks]\n";

    std::mutex              mutex;
    std::condition_variable changed;
    bool                    fired = false;

    const config::FileWatcher watcher(file, [&] -> void {
        const std::scoped_lock<std::mutex> lock(mutex);
        fired = true;
        changed.notify_all();
    });

    // Saves the way sed -i and many editors do, writing the new contents under another name and
    // renaming that over the file, until the watcher reports one or the deadline passes.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    std::unique_lock<std::mutex> lock(mutex);
    while (!fired && std::chrono::steady_clock::now() < deadline) {
        lock.unlock();
        std::ofstream(saved) << "[Hooks]\n; saved\n";
        REQUIRE(MoveFileExW(saved.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING) != FALSE);
        lock.lock();
        changed.wait_for(lock, std::chrono::milliseconds(250), [&] -> bool { return fired; });
    }
    CHECK(fired);
}
