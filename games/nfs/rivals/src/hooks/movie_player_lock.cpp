#include "games/nfs/rivals/hooks/movie_player_lock.hpp"

#include <cstdint>

#include <string_view>
#include <utility>

#include <Windows.h>

#include "core/logger.hpp"

#include "core/mem/hook.hpp"
#include "core/mem/insn.hpp"

#include "games/nfs/rivals/hooks/pause.hpp"
#include "games/nfs/rivals/registry.hpp"

namespace games::nfs::rivals {
    namespace {
        /// `DxThreadOwnershipCs::lock(this)` and `unlock(this)`.
        using DxLockFn = void (*)(std::uintptr_t);

        std::uintptr_t g_dx_global = 0; ///< Global holding the live `DxThreadOwnershipCs`.

        /// Lock object the poll on this thread holds, or 0.
        thread_local std::uintptr_t t_held = 0;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        mem::MidHook g_poll_hook;
        mem::MidHook g_exit_hook;
        mem::MidHook g_stop_hook;
#pragma clang diagnostic pop

        void call_slot(std::uintptr_t object, std::size_t slot) {
            const auto vtable = mem::read<std::uintptr_t>(object);
            reinterpret_cast<DxLockFn>(mem::read<std::uintptr_t>(vtable + slot))(object);
        }

        // UI movie slot update, after the slot's own critical section is released and before the
        // player is polled; slot in rdi.
        struct PollPlayer {
            [[maybe_unused]] static constexpr std::string_view name = "MoviePlayerLock";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (t_held != 0 || !registry().enabled<MoviePlayerLockHook>() ||
                    mem::read<std::uintptr_t>(regs.rdi + k_movie_slot_player) == 0) {
                    return;
                }
                const auto dx = mem::read<std::uintptr_t>(g_dx_global);
                if (dx == 0) {
                    return;
                }
                call_slot(dx, k_dx_lock_slot);
                t_held = dx;
            }
        };

        // The slot update's only exit, which every path after the poll reaches.
        struct PollExit {
            [[maybe_unused]] static constexpr std::string_view name = "MoviePlayerLock";

            [[maybe_unused]] static void operator()(mem::Registers & /*regs*/) {
                if (const auto dx = std::exchange(t_held, 0); dx != 0) {
                    call_slot(dx, k_dx_unlock_slot);
                }
            }
        };

        // UI movie slot stop entry, slot in rcx: logged while tracing, to tell which thread stops
        // videos.
        struct StopEntry {
            [[maybe_unused]] static constexpr std::string_view name = "MoviePlayerLock";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                auto &reg = registry();
                if (!reg.enabled<TraceHook>() || !reg.config<TraceHook>().trace.get()) {
                    return;
                }
                logger::get()->info(
                    "[Trace] movie stop slot={:#x} player={:#x} tid={} main_tid={} from={:#x}",
                    regs.rcx,
                    mem::read<std::uintptr_t>(regs.rcx + k_movie_slot_player),
                    GetCurrentThreadId(),
                    main_thread_id(),
                    mem::read<std::uintptr_t>(regs.rsp));
            }
        };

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
        if (addrs.movie_stop) {
            nr::install_one<nr::StopEntry>(nr::g_stop_hook, *addrs.movie_stop);
        }

        logger::get()->info("NFSRivals MoviePlayerLockHook: installed at 0x{:X} and 0x{:X} (device "
                            "lock global 0x{:X})",
                            addrs.movie_poll_player.value(),
                            addrs.movie_poll_exit.value(),
                            nr::g_dx_global);
        return true;
    }
} // namespace hooks
