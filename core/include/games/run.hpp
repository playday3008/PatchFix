#pragma once

#include <cstddef>
#include <cstdint>

#include <chrono>
#include <exception>
#include <expected>
#include <filesystem>
#include <memory>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

#include <Windows.h>

#include <mini/ini.h>

#include "core/logger.hpp"

#include "core/config/file_watcher.hpp"
#include "core/diagnostics/crash_journal.hpp"
#include "core/diagnostics/crash_report.hpp"
#include "core/diagnostics/minidump.hpp"
#include "core/diagnostics/stack_walker.hpp"
#include "core/diagnostics/unhandled_filter.hpp"
#include "core/mem/protect.hpp"
#include "core/mem/trampoline_pool.hpp"
#include "core/patterns/scan_settled.hpp"
#include "core/patterns/signatures.hpp"
#include "core/vmp/debug_breakin.hpp"
#include "core/vmp/integrity_bypass.hpp"
#include "core/win32/module.hpp"
#include "core/win32/utf8.hpp"

#include "games/game_data.hpp"
#include "games/scan.hpp"

namespace games::detail {
    /// Resolves `game_data<G>::scan_entries` with `patterns::find_unique`.
    template<ValidGameData G>
    auto scan() -> ScanOutcome<typename game_data<G>::ResolvedAddresses> {
        return resolve_scan_entries<typename game_data<G>::ResolvedAddresses>(
            game_data<G>::scan_entries,
            [](std::string_view name,
               std::string_view bytes,
               std::ptrdiff_t   offset) -> std::expected<std::uintptr_t, std::string> {
                return patterns::find_unique(name, bytes, offset);
            });
    }

    /// Scans until `patterns::settle_scan` says the result is final, for code Origin's DRM may
    /// still be decrypting, or until `stop` is requested, and returns the last scan. An attempt
    /// counts the fields it resolved against the distinct fields of `scan_entries`, so
    /// alternatives for other builds that stay unmatched do not hold the scan open. The `.text`
    /// range is recomputed before every scan, since pages appear as they are decrypted. Nothing
    /// found yet is waited out for up to 10 minutes by polling `patterns::text_fingerprint()`; a
    /// scan that keeps changing is given 30 s.
    template<ValidGameData G>
    auto scan_until_settled(const std::stop_token &stop)
        -> ScanOutcome<typename game_data<G>::ResolvedAddresses> {
        using Addrs = game_data<G>::ResolvedAddresses;

        patterns::SettleTiming timing;
        timing.now = [] -> std::chrono::steady_clock::time_point {
            return std::chrono::steady_clock::now();
        };
        timing.sleep = [](std::chrono::milliseconds d) -> void {
            std::this_thread::sleep_for(d);
        };

        ScanOutcome<Addrs>  last;
        const std::uint64_t initial = patterns::text_fingerprint();
        const auto          outcome = patterns::settle_scan(
            [prev = initial] mutable -> bool {
                // True only when the section moved since the last poll, so a change that
                // yields nothing is not rescanned every 50 ms.
                const std::uint64_t now = patterns::text_fingerprint();
                return std::exchange(prev, now) != now;
            },
            [&] -> std::size_t {
                patterns::refresh_text_range();
                last = scan<G>();
                return last.resolved.size();
            },
            distinct_scan_fields<Addrs>(game_data<G>::scan_entries),
            timing,
            stop);

        switch (outcome.result) {
            case patterns::SettleResult::settled:
                logger::get()->info("Pattern scan settled after {} attempt(s)", outcome.attempts);
                break;
            case patterns::SettleResult::still_changing:
                logger::get()->warn("Pattern scan still changing after {} attempt(s), using it",
                                    outcome.attempts);
                break;
            case patterns::SettleResult::never_found:
                logger::get()->warn(
                    "Nothing decrypted after {} minutes ({} attempt(s)), unsupported build?",
                    timing.nothing_limit.count(),
                    outcome.attempts);
                break;
            case patterns::SettleResult::stopped:
                logger::get()->warn("Pattern scan stopped after {} attempt(s), using it",
                                    outcome.attempts);
                break;
            default:
                std::unreachable();
        }
        return last;
    }

    /// Logs where each field resolved to, the misses another signature made up for, and the
    /// signatures whose field stayed empty.
    template<typename Addrs>
    void log_scan(const ScanOutcome<Addrs> &outcome) {
        for (const auto &[name, address] : outcome.resolved) {
            logger::get()->trace("Pattern {}: 0x{:X}", name, address);
        }
        for (const auto &error : outcome.superseded) {
            logger::get()->debug("{} (another signature for the same address matched)", error);
        }
        for (const auto &error : outcome.missing) {
            logger::get()->warn("{}", error);
        }
        logger::get()->info("Pattern scan: {}",
                            outcome.missing.empty() ? "all found" : "some missing");
    }

    /// The part of `games::run()` after logging and crash reporting are up. For a VMProtect game it
    /// arms the integrity bypass and waits for the packer. It then opens the crash journal next to
    /// the INI and warns if the previous session died with hooks active. It then reads the INI and
    /// resolves `game_data<G>::scan_entries`, for a game with Origin's DRM repeating the scan until
    /// it settles, installs the registry's hooks, lifts the bypass again and starts the INI
    /// watcher. An exception from `install_all` is logged and ends the function there, with the
    /// bypass still armed and no watcher started.
    ///
    /// @param registry Captured by the watcher's callback, so it must outlive the plugin.
    /// @param ini_path INI to read and watch; the crash journal goes next to it.
    /// @param stop Ends the VMProtect wait and the repeated scan early; initialization continues
    /// either way.
    template<ValidGameData G, typename Registry>
    void init_hooks(Registry                    &registry,
                    const std::filesystem::path &ini_path,
                    const std::stop_token       &stop) {
        using Data  = games::game_data<G>;
        using Addrs = Data::ResolvedAddresses;

        if constexpr (games::game_is_vmprotect<G>) {
            // Arming happens here rather than in DllMain so it is scoped to the game
            // this plugin actually matched. The packer needs seconds to unpack and
            // spawn its integrity thread, so the few milliseconds spent reaching this
            // point cost nothing against that window.
            if (!vmp::integrity_bypass::install(GetModuleHandleW(nullptr),
                                                Data::vmp_section_prefix)) {
                logger::get()->warn("VMP bypass install failed, patches may not stick");
            }
            mem::protect::set_method(mem::protect::Method::nt_protect);
            vmp::integrity_bypass::wait_for_unpack(stop);
            vmp::integrity_bypass::wait_for_integrity_thread(stop);
            logger::get()->info("VMP bypass active, .text writable via NtProtectVirtualMemory");

            // After the packer has run: it installs the DbgUiRemoteBreakin hook
            // during startup, so restoring earlier would simply be overwritten.
            auto breakin = vmp::debug_breakin::restore();
            logger::get()->info("DbgUiRemoteBreakin: {}", vmp::debug_breakin::state_name(breakin));
        }

        auto journal_path = std::filesystem::path(ini_path).replace_extension(".journal");
        diagnostics::crash_journal::open(journal_path);

        auto prev = diagnostics::crash_journal::read_previous();
        if (!prev.clean && !prev.hooks_active.empty()) {
            logger::get()->warn("Previous session did not shut down cleanly (started {})",
                                prev.timestamp);
            std::string hook_list;
            for (const auto &h : prev.hooks_active) {
                if (!hook_list.empty()) {
                    hook_list += ", ";
                }
                hook_list += h;
            }
            logger::get()->warn("Hooks active at crash: {}", hook_list);
            logger::get()->warn("Check the log file from the previous session for crash details");
        }

        diagnostics::crash_journal::write_session_start();

        const mINI::INIFile file(ini_path);
        mINI::INIStructure  ini;
        if (!file.read(ini)) {
            logger::get()->warn("Failed to read INI, using defaults");
        }
        logger::get()->trace("INI loaded from {}", win32::utf8::from_path(ini_path));

        const auto scanned = [&] -> ScanOutcome<Addrs> {
            if constexpr (games::game_has_origin_drm<G>) {
                return scan_until_settled<G>(stop);
            } else {
                return scan<G>();
            }
        }();
        log_scan(scanned);

        try {
            registry.template install_all<Data>(scanned.addrs, ini);
        } catch (const std::exception &e) {
            logger::get()->critical("install_all failed: {}", e.what());
            return;
        } catch (...) {
            logger::get()->critical("install_all failed: unknown exception");
            return;
        }
        logger::get()->info("Hook registry initialized");

        diagnostics::crash_journal::write_init_complete();

        if constexpr (games::game_is_vmprotect<G>) {
            vmp::integrity_bypass::uninstall();
        }

        // Runs on the watcher thread, where an escaping exception would terminate the game.
        config::watcher() = std::make_unique<config::FileWatcher>(
            ini_path,
            [ini_file = ini_path, &registry] -> auto {
                try {
                    logger::get()->info("INI change detected, reloading...");
                    const mINI::INIFile f(ini_file);
                    mINI::INIStructure  data;
                    if (f.read(data)) {
                        registry.reload(data);
                    } else {
                        logger::get()->warn("Config reload failed: could not read INI");
                    }
                } catch (const std::exception &e) {
                    logger::get()->error("Config reload failed: {}", e.what());
                }
            });
        logger::get()->info("File watcher started for {}", win32::utf8::from_path(ini_path));
    }
} // namespace games::detail

namespace games {
    /// Initializes the plugin for game `G`, or returns at once when the host executable's file
    /// name is not exactly `game_data<G>::exe_name`, compared case-sensitively.
    ///
    /// Opens the log and the INI next to the DLL, named after the version resource's internal name
    /// (the DLL's stem when that is missing), installs crash reporting, resolves
    /// `game_data<G>::scan_entries`, installs the registry's hooks and starts the INI
    /// watcher. Missing signatures are logged and installation goes ahead; an exception from
    /// `install_all` is logged and the INI watcher is not started.
    ///
    /// For a VMProtect game it blocks before scanning until the packer has unpacked and started its
    /// integrity thread, and for a game with Origin's DRM it repeats the scan until it settles, up
    /// to 30 s while the result keeps changing and 10 minutes while nothing matches.
    ///
    /// @param hModule This plugin's own module, which locates the log, the INI and the version
    /// resource.
    /// @param stop Ends the VMProtect wait and the repeated scan early; initialization continues
    /// either way.
    /// @param registry Captured by the watcher's callback, so it must outlive the plugin.
    template<ValidGameData G, typename Registry>
    void run(HMODULE hModule, const std::stop_token &stop, Registry &registry) {
        auto dll_dir  = win32::module::path(hModule).parent_path();
        auto exe_name = win32::utf8::from_path(win32::module::path(nullptr).filename());

        if (exe_name != games::game_data<G>::exe_name) {
            return;
        }

        // The version resource names the plugin as built, so a renamed .asi
        // still finds its own INI and log.
        auto info     = win32::module::version_info(hModule);
        auto log_name = info && !info->internal_name.empty()
                            ? info->internal_name
                            : win32::utf8::from_path(win32::module::path(hModule).stem());
        auto version  = info && !info->product_version.empty() ? info->product_version
                                                               : std::string("UNKNOWN");

        logger::init(dll_dir / (log_name + ".log"));
        logger::get()->info("{} v{} initializing for {}", log_name, version, exe_name);

        diagnostics::init_dbghelp();
        diagnostics::minidump::init(win32::module::path(hModule).replace_extension());

        if (diagnostics::unhandled_filter::install([](EXCEPTION_POINTERS *ep) -> void {
                diagnostics::ReportGate gate;
                if (!gate) {
                    diagnostics::log_crash_report_lightweight(ep);
                    return;
                }
                diagnostics::log_crash_report(ep, "unhandled exception");
                diagnostics::minidump::write(ep);
                gate.end();
            })) {
            logger::get()->trace("Unhandled exception filter installed");
        } else {
            logger::get()->warn(
                "Unhandled exception filter: hook failed, crashes in game code get no "
                "full report");
        }

        mem::trampoline_pool::log_main_image_reservation();

        auto ini_path = dll_dir / (log_name + ".ini");
        detail::init_hooks<G>(registry, ini_path, stop);
    }
} // namespace games
