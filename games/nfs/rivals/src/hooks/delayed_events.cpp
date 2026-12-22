#include "games/nfs/rivals/hooks/delayed_events.hpp"

#include <cstdint>

#include <string_view>
#include <utility>

#include "core/logger.hpp"

#include "core/mem/hook.hpp"
#include "core/mem/insn.hpp"
#include "core/mem/lifetime.hpp"
#include "core/mem/write.hpp"

#include "games/nfs/rivals/registry.hpp"
#include "games/nfs/rivals/structs.hpp"

namespace games::nfs::rivals {
    namespace {
        /// The `DelayEntity` updater's `remove(updater, entity, all)`: takes the entity's queued
        /// events off the queue, one or all, counting each off its pending count.
        using RemoveQueued = void (*)(std::uintptr_t, std::uintptr_t, bool);

        RemoveQueued   g_remove_queued = nullptr;
        std::uintptr_t g_updaters      = 0; ///< The two realms' `DelayEntity` updaters.

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        mem::MidHook g_hook;
#pragma clang diagnostic pop

        /// From the matched cancel: the `lea rcx, [updaters]` and the remover `call`.
        constexpr std::uintptr_t k_cancel_updaters_lea = 0x47;
        constexpr std::uintptr_t k_cancel_remove_call  = 0x61;

        // DelayEntity's teardown, after the base class's, entity in rbx; the game's own cancel,
        // which goes by the entity's Delay, comes next and then finds nothing left.
        struct Teardown {
            [[maybe_unused]] static constexpr std::string_view name = "DelayedEvents";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const std::uintptr_t entity = regs.rbx;
                const auto          &delay = *mem::start_lifetime_as<const fb::DelayEntity>(entity);
                if (!registry().enabled<DelayedEventsHook>() || delay.Pending == 0) {
                    return;
                }
                const std::uintptr_t realm = delay.Flags & k_entity_flags_realm;
                const auto           updater =
                    mem::read<std::uintptr_t>(g_updaters + (realm * sizeof(std::uintptr_t)));
                if (updater != 0) {
                    g_remove_queued(updater, entity, true);
                }
            }
        };
    } // namespace
} // namespace games::nfs::rivals

namespace hooks {
    auto HookTraits<games::nfs::rivals::DelayedEventsHook>::install(const Addrs &addrs) -> bool {
        namespace nr        = games::nfs::rivals;
        const auto cancel   = addrs.delay_entity_cancel.value();
        nr::g_updaters      = mem::insn::read_rel(cancel + nr::k_cancel_updaters_lea + 3);
        nr::g_remove_queued = reinterpret_cast<nr::RemoveQueued>(
            mem::insn::read_rel(cancel + nr::k_cancel_remove_call + 1));
        const auto site   = addrs.delay_entity_teardown.value();
        auto       result = mem::hook::make<nr::Teardown>(site);
        if (!result) {
            logger::get()->error("NFSRivals DelayedEventsHook: {}", result.error());
            return false;
        }
        nr::g_hook = std::move(*result);
        logger::get()->info("NFSRivals DelayedEventsHook: installed at 0x{:X} (updaters 0x{:X})",
                            site,
                            nr::g_updaters);
        return true;
    }
} // namespace hooks
