#include <memory>
#include <stop_token>
#include <thread>
#include <tuple>

#include <Windows.h>

#include "core/logger.hpp"

#include "core/config/file_watcher.hpp"
#include "core/diagnostics/address_registry.hpp"
#include "core/diagnostics/crash_handler.hpp"
#include "core/diagnostics/crash_journal.hpp"
#include "core/diagnostics/crash_report.hpp"
#include "core/diagnostics/unhandled_filter.hpp"
#include "core/mem/trampoline_pool.hpp"
#include "core/vmp/integrity_bypass.hpp"
#include "core/win32/timer_resolution.hpp"

#include "games/entry.hpp"

namespace {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
    // The init thread must never be joined from DllMain (see the detach path
    // below), and std::jthread joins in its destructor, so ownership is released
    // rather than destroyed at a point where joining would deadlock.
    std::unique_ptr<std::jthread> g_init_thread;
#pragma clang diagnostic pop

    void guarded_init(HMODULE hModule, const std::stop_token &stop) {
        __try {
            games::init(hModule, stop);
        } __except (diagnostics::fault_filter(GetExceptionInformation(), "games::init")) {
            logger::crash().critical("Fatal exception during init: plugin disabled");
        }
    }
} // namespace

// NOLINTNEXTLINE(misc-use-internal-linkage, modernize-use-trailing-return-type)
BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID lpReserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        diagnostics::address_registry::register_plugin_module(hModule);
        diagnostics::crash_handler::install();
        // Before the init thread: the game claims memory near its image while
        // init waits on VMProtect, leaving no room for trampolines by hook time.
        mem::trampoline_pool::reserve_near_main_image();
        g_init_thread = std::make_unique<std::jthread>(
            [hModule](const std::stop_token &stop) -> void { guarded_init(hModule, stop); });
    } else if (reason == DLL_PROCESS_DETACH) {
        // Neither thread may be joined here. DllMain runs under the loader lock,
        // and both the init thread (LoadLibraryA for dbghelp) and the watcher
        // thread (spdlog, registry reload) can block on it, so joining deadlocks.
        // On process exit (lpReserved non-null) every other thread has already
        // been terminated, so a join could never complete at all.
        if (g_init_thread) {
            g_init_thread->request_stop();
            std::ignore = g_init_thread.release();
        }
        if (config::watcher()) {
            config::watcher()->stop();
            std::ignore = config::watcher().release();
        }

        // On process exit the OS reclaims everything, and the remaining calls all
        // touch state the terminated threads may have been holding locks over.
        // The journal write is the exception: it takes no lock of ours, and if a
        // terminated thread left the heap lock held, Windows ends the process
        // instead of waiting, which only loses the marker. A crash never reaches
        // this point, so this is what marks a normal exit as clean.
        if (lpReserved != nullptr) {
            diagnostics::crash_journal::write_session_clean();
            return TRUE;
        }

        vmp::integrity_bypass::uninstall();
        win32::timer_resolution::restore();
        diagnostics::crash_journal::write_session_clean();
        diagnostics::crash_journal::close();
        diagnostics::unhandled_filter::uninstall();
        diagnostics::crash_handler::uninstall();
        logger::shutdown();
    }
    return TRUE;
}
