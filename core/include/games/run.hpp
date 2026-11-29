#pragma once

#include <exception>
#include <filesystem>
#include <memory>
#include <stop_token>
#include <string>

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
#include "core/patterns/signatures.hpp"
#include "core/vmp/debug_breakin.hpp"
#include "core/vmp/integrity_bypass.hpp"
#include "core/win32/module.hpp"
#include "core/win32/utf8.hpp"

#include "games/game_data.hpp"

namespace games::detail {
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

        Addrs addrs;
        bool  all_found = true;
        for (const auto &entry : Data::scan_entries) {
            auto result = patterns::find_unique(entry.name, entry.bytes, entry.offset);
            if (result) {
                addrs.*(entry.field) = *result;
                logger::get()->trace("Pattern {}: 0x{:X}", entry.name, *result);
            } else {
                all_found = false;
                logger::get()->warn("{}", result.error());
            }
        }
        logger::get()->info("Pattern scan: {}", all_found ? "all found" : "some missing");

        try {
            registry.template install_all<Data>(addrs, ini);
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
        config::watcher() =
            std::make_unique<config::FileWatcher>(ini_path, [ini = ini_path, &registry] -> auto {
                try {
                    logger::get()->info("INI change detected, reloading...");
                    const mINI::INIFile f(ini);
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
        diagnostics::minidump::init();

        if (diagnostics::unhandled_filter::install([](EXCEPTION_POINTERS *ep) -> void {
                diagnostics::log_crash_report(ep, "unhandled exception");
                diagnostics::minidump::write(ep);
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
