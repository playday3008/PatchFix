#include "games/nfs/rivals/hooks/pause.hpp"

#include <cstdint>

#include <atomic>
#include <string_view>
#include <utility>

#include <Windows.h>

#include "core/logger.hpp"

#include "core/mem/hook.hpp"
#include "core/mem/write.hpp"

#include "games/nfs/rivals/registry.hpp"

namespace games::nfs::rivals {
    namespace {
        // Set by resolve_menu_root() at install.
        std::atomic<std::uintptr_t> g_menu_root_global {0};

        std::atomic<std::uintptr_t> g_main {0};
        std::atomic<std::uint32_t>  g_main_thread {0};
        std::atomic<std::uint64_t>  g_main_frames {0};

        // Only the main update calls the hook, so the latch needs no synchronization.
        PauseLatch g_latch;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        mem::MidHook g_hook;
#pragma clang diagnostic pop

        struct PauseFrame {
            [[maybe_unused]] static constexpr std::string_view name = "Pause";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const std::uintptr_t main = regs.rsi;
                g_main.store(main, std::memory_order_relaxed);
                g_main_thread.store(GetCurrentThreadId(), std::memory_order_relaxed);
                g_main_frames.fetch_add(1, std::memory_order_relaxed);

                auto      &reg = registry();
                const bool want =
                    reg.enabled<PauseHook>() && reg.config<PauseHook>().pause_in_menu.get() &&
                    mem::read<std::uintptr_t>(main + k_main_server) != 0 && pause_menu_open();

                auto      &flag  = *reinterpret_cast<std::uint8_t *>(main + k_main_paused);
                const auto write = g_latch.update(want, flag != 0);
                if (write) {
                    flag = *write ? 1 : 0;
                    logger::get()->debug("NFSRivals PauseHook: {} the game",
                                         *write ? "paused" : "resumed");
                }
            }
        };
    } // namespace

    auto last_main() -> std::uintptr_t {
        return g_main.load(std::memory_order_relaxed);
    }

    auto main_frame_count() -> std::uint64_t {
        return g_main_frames.load(std::memory_order_relaxed);
    }

    auto main_thread_id() -> std::uint32_t {
        return g_main_thread.load(std::memory_order_relaxed);
    }

    void resolve_menu_root(std::uintptr_t menu_root_clear) {
        // mov qword [menuRoot], 0: 11 bytes at +0x10, disp32 at +0x13.
        g_menu_root_global.store(
            menu_root_clear + 0x1B +
                static_cast<std::uintptr_t>(mem::read<std::int32_t>(menu_root_clear + 0x13)),
            std::memory_order_relaxed);
    }

    auto menu_root() -> std::uintptr_t {
        const auto global = g_menu_root_global.load(std::memory_order_relaxed);
        return global != 0 ? mem::read<std::uintptr_t>(global) : 0;
    }

    auto pause_menu_open() -> bool {
        const auto root = menu_root();
        if (root == 0 || mem::read<std::uint8_t>(root + k_widget_shown) == 0) {
            return false;
        }
        const auto data = mem::read<std::uintptr_t>(root + k_menu_root_data);
        return data != 0 && mem::read<std::uint8_t>(data + k_menu_data_in_garage) == 0;
    }
} // namespace games::nfs::rivals

namespace hooks {
    auto HookTraits<games::nfs::rivals::PauseHook>::install(const Addrs &addrs) -> bool {
        games::nfs::rivals::resolve_menu_root(addrs.menu_root_clear.value());

        const auto addr   = addrs.main_pause_scale.value();
        auto       result = mem::hook::make<games::nfs::rivals::PauseFrame>(addr);
        if (!result) {
            logger::get()->error("NFSRivals PauseHook: {}", result.error());
            return false;
        }
        games::nfs::rivals::g_hook = std::move(*result);

        logger::get()->info("NFSRivals PauseHook: installed at 0x{:X}", addr);
        return true;
    }
} // namespace hooks
