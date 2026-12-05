#include "games/nfs/rivals/hooks/pause.hpp"

#include <cstdint>

#include <array>
#include <atomic>
#include <optional>
#include <string_view>
#include <utility>

#include <Windows.h>

#include "core/logger.hpp"

#include "core/mem/hook.hpp"
#include "core/mem/insn.hpp"
#include "core/mem/write.hpp"

#include "games/nfs/rivals/registry.hpp"

namespace games::nfs::rivals {
    namespace {
        /// Audio manager: vtable slot of `pauseCategory(category, pause)`, a thunk that loads the
        /// mixer global and tail-jumps to the mixer's implementation.
        constexpr std::uintptr_t k_audio_pause_category_slot = 0xC8;
        /// Mixer: array of category pause entries; entry 0 is the root category every
        /// `SoundPauseEntity` pauses.
        constexpr std::uintptr_t k_mixer_categories = 0x16F0;
        /// Category entry: pause reference count.
        constexpr std::uintptr_t k_category_pause_count = 0xC;

        // Set by resolve_audio_manager() at install. The mixer global is resolved lazily, from
        // the main update or the trace's event hook, because the audio manager does not exist
        // yet at install time.
        std::atomic<std::uintptr_t> g_audio_manager_global {0};
        std::atomic<std::uintptr_t> g_mixer_global {0};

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

        // Finds the mixer global through the audio manager's pauseCategory thunk
        // (`mov rcx, [mixer]; jmp impl`). 0 while the audio manager is missing or the thunk
        // does not look as expected.
        auto resolve_mixer_global() -> std::uintptr_t {
            const auto global = g_audio_manager_global.load(std::memory_order_relaxed);
            if (global == 0) {
                return 0;
            }
            const auto manager = mem::read<std::uintptr_t>(global);
            if (manager == 0) {
                return 0;
            }
            const auto vtable = mem::read<std::uintptr_t>(manager);
            const auto thunk  = mem::read<std::uintptr_t>(vtable + k_audio_pause_category_slot);
            constexpr std::array<std::uint8_t, 3> mov_rcx_rip {0x48, 0x8B, 0x0D};
            if (mem::read<std::array<std::uint8_t, 3>>(thunk) != mov_rcx_rip ||
                mem::read<std::uint8_t>(thunk + 7) != 0xE9) {
                return 0;
            }
            return mem::insn::read_rel(thunk + 3);
        }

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
                    mem::read<std::uintptr_t>(main + k_main_server) != 0 && game_audio_paused();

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

    void resolve_audio_manager(std::uintptr_t sound_pause_event) {
        // push rdi; sub rsp, 20h; mov rdi, rcx; mov rcx, [manager]
        g_audio_manager_global.store(mem::insn::read_rel(sound_pause_event + 12),
                                     std::memory_order_relaxed);
    }

    auto game_audio_pause_count() -> std::optional<std::int32_t> {
        auto mixer_global = g_mixer_global.load(std::memory_order_relaxed);
        if (mixer_global == 0) {
            mixer_global = resolve_mixer_global();
            if (mixer_global == 0) {
                return std::nullopt;
            }
            g_mixer_global.store(mixer_global, std::memory_order_relaxed);
        }
        const auto mixer = mem::read<std::uintptr_t>(mixer_global);
        if (mixer == 0) {
            return std::nullopt;
        }
        const auto categories = mem::read<std::uintptr_t>(mixer + k_mixer_categories);
        if (categories == 0) {
            return std::nullopt;
        }
        return mem::read<std::int32_t>(categories + k_category_pause_count);
    }

    auto game_audio_paused() -> bool {
        return game_audio_pause_count().value_or(0) > 0;
    }
} // namespace games::nfs::rivals

namespace hooks {
    auto HookTraits<games::nfs::rivals::PauseHook>::install(const Addrs &addrs) -> bool {
        games::nfs::rivals::resolve_audio_manager(addrs.sound_pause_event.value());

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
