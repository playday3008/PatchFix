#pragma once

#include <stop_token>
#include <string_view>

#include <Windows.h>

namespace vmp::integrity_bypass {
    /// Keeps VMProtect's integrity-check thread from running so patched code survives.
    ///
    /// Hooks `CreateThread` and swaps in an empty start routine for any thread whose entry lies
    /// in, or whose first instruction calls or jumps into, a section of `game_module` whose name
    /// starts with `vmp_section_prefix`. Also clears the PEB `BeingDebugged` flag. Returns false if
    /// no such section exists or the hook cannot be armed. Call once, before the packer spawns its
    /// threads.
    [[nodiscard]] auto install(HMODULE game_module, std::string_view vmp_section_prefix) -> bool;

    /// True between a successful `install` and `uninstall`.
    [[nodiscard]] auto active() -> bool;

    /// Blocks until the first byte of the installed module's `.text` is nonzero, meaning the packer
    /// has unpacked it. Polls every 10 ms and gives up after 30 s or once `stop` is
    /// requested, logging a warning either way. Returns at once if the bypass is inactive or the
    /// module has no `.text`.
    void wait_for_unpack(const std::stop_token &stop);

    /// Blocks until the hook has caught at least one VMProtect thread. Polls every 100 ms and gives
    /// up after 30 s or once `stop` is requested, logging a warning either way. Returns at once if
    /// the bypass is inactive.
    void wait_for_integrity_thread(const std::stop_token &stop);

    /// Removes the `CreateThread` hook. No-op if the bypass is inactive.
    void uninstall();
} // namespace vmp::integrity_bypass
