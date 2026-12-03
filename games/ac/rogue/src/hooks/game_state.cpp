#include "games/ac/rogue/hooks/game_state.hpp"

#include <cstdint>

#include <atomic>
#include <string_view>
#include <utility>

#include "core/logger.hpp"

#include "core/mem/hook.hpp"

#include "games/ac/rogue/structs.hpp"

namespace hooks {
    auto is_in_game() -> std::atomic<bool> & {
        static std::atomic<bool> instance {false};
        return instance;
    }

    namespace {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        mem::MidHook g_unpause_hook;
        mem::MidHook g_pause_hook;
        mem::MidHook g_pause2_hook;
#pragma clang diagnostic pop

        using Tag = games::ac::rogue::GameStateHook;

        // Each hook replaces a `mov byte [<base>+2C0h], imm` through a different
        // base register, so the flag has to be written through that same register.
        // Going via the g_pGameState global instead would drop the write entirely
        // during the window where the global is still null, and the original
        // instruction is gone, so nothing else would set it.
        void write_pause_flag(std::uintptr_t base, std::uint8_t value, std::string_view site) {
            if (base == 0) {
                logger::get()->warn("GameStateHook: {} with a null state pointer", site);
                return;
            }

            auto *state       = reinterpret_cast<games::ac::rogue::WhiteRoomManager *>(base);
            state->pause_flag = value;

            logger::get()->trace("GameStateHook: {} (pause_mode={}, is_ready={}, state_index={})",
                                 site,
                                 state->pause_mode,
                                 state->is_ready,
                                 state->state_index);
        }

        struct GameUnpause {
            [[maybe_unused]] static constexpr std::string_view name = "GameState/Unpause";

            /// Replays the erased `mov byte [rcx+2C0h], 0`.
            [[maybe_unused]] static void replay(mem::Registers &regs) {
                reinterpret_cast<games::ac::rogue::WhiteRoomManager *>(regs.rcx)->pause_flag = 0;
            }

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                is_in_game().store(true, std::memory_order_relaxed);
                write_pause_flag(regs.rcx, 0, "unpause");
            }
        };

        struct GamePause {
            [[maybe_unused]] static constexpr std::string_view name = "GameState/Pause";

            /// Replays the erased `mov byte [r8+2C0h], 1`.
            [[maybe_unused]] static void replay(mem::Registers &regs) {
                reinterpret_cast<games::ac::rogue::WhiteRoomManager *>(regs.r8)->pause_flag = 1;
            }

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                is_in_game().store(false, std::memory_order_relaxed);
                write_pause_flag(regs.r8, 1, "pause");
            }
        };

        struct GamePause2 {
            [[maybe_unused]] static constexpr std::string_view name = "GameState/Pause2";

            /// Replays the erased `mov byte [rdi+2C0h], 1`.
            [[maybe_unused]] static void replay(mem::Registers &regs) {
                reinterpret_cast<games::ac::rogue::WhiteRoomManager *>(regs.rdi)->pause_flag = 1;
            }

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                is_in_game().store(false, std::memory_order_relaxed);
                write_pause_flag(regs.rdi, 1, "pause2");
            }
        };
    } // namespace

    auto HookTraits<games::ac::rogue::GameStateHook>::install(const Addrs &addrs) -> bool {
        logger::get()->trace("GameStateHook: installing");

        auto unpause = addrs.game_unpause.value();
        auto pause   = addrs.game_pause.value();
        if (auto h = mem::hook::make<GameUnpause>(unpause, unpause + 7)) {
            g_unpause_hook = std::move(*h);
        } else {
            logger::get()->error("GameStateHook: unpause hook failed: {}", h.error());
            return false;
        }
        if (auto h = mem::hook::make<GamePause>(pause, pause + 8)) {
            g_pause_hook = std::move(*h);
        } else {
            logger::get()->error("GameStateHook: pause hook failed: {}", h.error());
            return false;
        }
        if (addrs.game_pause2) {
            auto pause2 = addrs.game_pause2.value();
            if (auto h = mem::hook::make<GamePause2>(pause2, pause2 + 7)) {
                g_pause2_hook = std::move(*h);
            } else {
                logger::get()->error("GameStateHook: pause2 hook failed: {}", h.error());
                return false;
            }
            logger::get()->trace("GameStateHook: pause2 hook at 0x{:X}", pause2);
        }
        logger::get()->trace("GameStateHook: installed");
        return true;
    }
} // namespace hooks
