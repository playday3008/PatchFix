#include "games/nfs/rivals/hooks/movie_player_lock.hpp"

#include <cstddef>
#include <cstdint>

#include <atomic>
#include <bit>
#include <string_view>
#include <utility>

#include <Windows.h>

#include "core/logger.hpp"

#include "core/mem/hook.hpp"
#include "core/mem/insn.hpp"
#include "core/mem/lifetime.hpp"
#include "core/mem/write.hpp"

#include "games/nfs/rivals/hooks/pause.hpp"
#include "games/nfs/rivals/registry.hpp"
#include "games/nfs/rivals/structs.hpp"

namespace games::nfs::rivals {
    namespace {
        std::uintptr_t g_dx_global = 0; ///< Global holding the live `DxThreadOwnershipCs`.

        /// Player the main thread's UI movie poll is using, or 0 outside the poll.
        std::atomic<std::uintptr_t> g_polled_player {0};

        /// Lock object the poll on this thread holds, or null.
        thread_local fb::DxThreadOwnershipCs *t_held = nullptr;

        /// Set once PollExit has faulted: it never runs again, so PollPlayer must not lock.
        std::atomic<bool> g_exit_dead {false};

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        mem::MidHook g_poll_hook;
        mem::MidHook g_exit_hook;
        mem::MidHook g_stop_hook;
        mem::MidHook g_free_hook;
#pragma clang diagnostic pop

        template<typename T>
        auto addr(const T *object) -> std::uintptr_t {
            return std::bit_cast<std::uintptr_t>(object);
        }

        auto slots(const fb::DxThreadOwnershipCs &lock) -> const fb::DxThreadOwnershipCsVtable & {
            return *mem::start_lifetime_as<const fb::DxThreadOwnershipCsVtable>(lock.vtable);
        }

        auto player_of(std::uintptr_t slot) -> std::uintptr_t {
            return addr(mem::start_lifetime_as<const fb::MovieSlot>(slot)->Player);
        }

        // UI movie slot update, after the slot's own critical section is released and before the
        // player is polled; slot in rdi.
        struct PollPlayer {
            [[maybe_unused]] static constexpr std::string_view name = "MoviePlayerLock";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                // The lock must never be taken without a working release.
                if (g_exit_dead.load(std::memory_order_relaxed)) {
                    return;
                }
                const auto player = player_of(regs.rdi);
                g_polled_player.store(player, std::memory_order_relaxed);
                if (t_held != nullptr || !registry().enabled<MoviePlayerLockHook>() ||
                    player == 0) {
                    return;
                }
                const auto dx = mem::read<std::uintptr_t>(g_dx_global);
                if (dx == 0) {
                    return;
                }
                auto *const lock = mem::start_lifetime_as<fb::DxThreadOwnershipCs>(dx);
                slots(*lock).Lock(lock);
                t_held = lock;
            }
        };

        // The slot update's only exit, which every path after the poll reaches.
        struct PollExit {
            [[maybe_unused]] static constexpr std::string_view name = "MoviePlayerLock";

            // The unlock is not retried: it may be what faulted.
            static void on_fault() { g_exit_dead.store(true, std::memory_order_relaxed); }

            [[maybe_unused]] static void operator()(mem::Registers & /*regs*/) {
                g_polled_player.store(0, std::memory_order_relaxed);
                if (auto *const lock = std::exchange(t_held, nullptr); lock != nullptr) {
                    slots(*lock).Unlock(lock);
                }
            }
        };

        auto tracing() -> bool {
            auto &reg = registry();
            return reg.enabled<TraceHook>() && reg.config<TraceHook>().trace.get();
        }

        // UI movie slot stop entry, slot in rcx: logged while tracing, to tell which thread stops
        // videos.
        struct StopEntry {
            [[maybe_unused]] static constexpr std::string_view name = "MoviePlayerLock";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (!tracing()) {
                    return;
                }
                logger::get()->info(
                    "[Trace] movie stop slot={:#x} player={:#x} tid={} main_tid={} from={:#x}",
                    regs.rcx,
                    player_of(regs.rcx),
                    GetCurrentThreadId(),
                    main_thread_id(),
                    mem::read<std::uintptr_t>(regs.rsp));
            }
        };

        // Movie player destructor body entry, player in rcx: logged while tracing, with the thread
        // and caller, to tell which path frees players.
        struct FreeEntry {
            [[maybe_unused]] static constexpr std::string_view name = "MoviePlayerLock";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (!tracing()) {
                    return;
                }
                logger::get()->info("[Trace] movie player free {:#x} tid={} main_tid={} from={:#x}",
                                    regs.rcx,
                                    GetCurrentThreadId(),
                                    main_thread_id(),
                                    mem::read<std::uintptr_t>(regs.rsp));
            }
        };

        void log_critical_section(std::string_view what, std::uintptr_t addr) {
            if (!readable(addr, sizeof(RTL_CRITICAL_SECTION))) {
                logger::get()->warn("[Trace] {} critical section {:#x}: not committed", what, addr);
                return;
            }
            const RTL_CRITICAL_SECTION cs =
                *mem::start_lifetime_as<const RTL_CRITICAL_SECTION>(addr);
            logger::get()->warn("[Trace] {} critical section {:#x}: debug_info={:#x} lock_count={} "
                                "recursion={} owner_tid={} semaphore={:#x} spin={:#x}",
                                what,
                                addr,
                                reinterpret_cast<std::uintptr_t>(cs.DebugInfo),
                                cs.LockCount,
                                cs.RecursionCount,
                                reinterpret_cast<std::uintptr_t>(cs.OwningThread),
                                reinterpret_cast<std::uintptr_t>(cs.LockSemaphore),
                                cs.SpinCount);
        }

        template<typename Functor>
        auto install_one(mem::MidHook &slot, std::uintptr_t addr) -> bool {
            auto result = mem::hook::make<Functor>(addr);
            if (!result) {
                logger::get()->error("NFSRivals MoviePlayerLockHook: 0x{:X}: {}",
                                     addr,
                                     result.error());
                return false;
            }
            slot = std::move(*result);
            return true;
        }
    } // namespace

    void log_movie_poll_state() {
        const auto player = g_polled_player.load(std::memory_order_relaxed);
        logger::get()->warn("[Trace] UI movie poll player={:#x} main_tid={}",
                            player,
                            main_thread_id());
        if (player != 0) {
            // The player may be freed already; nothing of it is read before the check.
            log_critical_section("movie player", player + offsetof(fb::MoviePlayer, Lock));
        }
        const auto dx = g_dx_global != 0 && readable(g_dx_global, sizeof(std::uintptr_t))
                            ? mem::read<std::uintptr_t>(g_dx_global)
                            : 0;
        if (dx == 0 || !readable(dx,
                                 offsetof(fb::DxThreadOwnershipCs, Lock) +
                                     sizeof(fb::DxThreadOwnershipCs::Lock))) {
            return;
        }
        const auto &lock = *mem::start_lifetime_as<const fb::DxThreadOwnershipCs>(dx);
        logger::get()->warn("[Trace] device lock {:#x}: owner={:#x} depth={}",
                            dx,
                            addr(lock.Owner),
                            lock.Depth);
        log_critical_section("device lock", dx + offsetof(fb::DxThreadOwnershipCs, Lock));
    }
} // namespace games::nfs::rivals

namespace hooks {
    auto HookTraits<games::nfs::rivals::MoviePlayerLockHook>::install(const Addrs &addrs) -> bool {
        namespace nr = games::nfs::rivals;
        // renderDispatch: push rbx; sub rsp, 20h; mov rcx, [DxThreadOwnershipCs] (+6, disp at +9)
        nr::g_dx_global = mem::insn::read_rel(addrs.render_dispatch.value() + 9);

        // Release first, so the lock can never be taken without its release in place.
        if (!nr::install_one<nr::PollExit>(nr::g_exit_hook, addrs.movie_poll_exit.value()) ||
            !nr::install_one<nr::PollPlayer>(nr::g_poll_hook, addrs.movie_poll_player.value())) {
            nr::g_exit_hook.reset();
            return false;
        }
        // The stop and free probes only log, so they go in only when tracing at startup.
        if (nr::tracing()) {
            if (addrs.movie_stop) {
                nr::install_one<nr::StopEntry>(nr::g_stop_hook, *addrs.movie_stop);
            }
            if (addrs.movie_player_free) {
                nr::install_one<nr::FreeEntry>(nr::g_free_hook, *addrs.movie_player_free);
            }
        }

        logger::get()->info("NFSRivals MoviePlayerLockHook: installed at 0x{:X} and 0x{:X} (device "
                            "lock global 0x{:X})",
                            addrs.movie_poll_player.value(),
                            addrs.movie_poll_exit.value(),
                            nr::g_dx_global);
        return true;
    }
} // namespace hooks
