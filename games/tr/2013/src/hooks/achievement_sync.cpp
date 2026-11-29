#include "games/tr/2013/hooks/achievement_sync.hpp"

#include <cstdint>

#include <string_view>
#include <utility>

#include "core/logger.hpp"

#include "core/mem/call.hpp"
#include "core/mem/hook.hpp"
#include "core/mem/insn.hpp"
#include "core/mem/write.hpp"

#include "games/tr/2013/registry.hpp"

namespace hooks {
    namespace {
        using Tag = games::tr::tr2013::AchievementSyncHook;

        // Earned achievements are kept as flag bytes in the profile, and the store
        // (Steam or Epic) is told when one is awarded. When progress is applied,
        // which happens on reaching the main menu, both builds walk the
        // single-player list and unlock in the store every achievement the profile
        // has flagged, so a profile moved to the other store brings those along.
        // The walk never covers the multiplayer list, so multiplayer achievements
        // stay locked in the new store until each one is earned again.
        //
        // The hook runs right before that walk and hands each flagged multiplayer
        // achievement to the game's grant function, the step of an award that
        // unlocks it in the store. Skipping the rest of the award keeps the popup,
        // the menu's "new" marker and the profile save out of it. Unlocking an
        // achievement the store already has changes nothing; one that fails while
        // the store is offline is tried again on the next walk.

        // grant(manager, entry); skips entries without a store achievement.
        using GrantFn = void __thiscall(void *manager, const void *entry);

        // Achievement table header {sp_count, sp_entries, mp_count, mp_entries},
        // loaded from game data.
        constexpr std::uintptr_t k_mp_count_offset   = 0x08;
        constexpr std::uintptr_t k_mp_entries_offset = 0x0C;
        constexpr std::uintptr_t k_entry_size        = 76;

        // The manager points at the profile data, whose multiplayer flag bytes
        // follow 512 single-player ones.
        constexpr std::uintptr_t k_mp_flags_offset = 0x1258;
        constexpr std::uint32_t  k_mp_flags_size   = 0x200;

        // The table-count function starts `push ebp; mov ebp, esp; mov eax,
        // [table]`; the address of the table pointer is the mov operand.
        constexpr std::uintptr_t k_table_operand_offset = 4;

        std::uintptr_t g_grant     = 0;
        std::uintptr_t g_table_ptr = 0;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        mem::MidHook g_hook;
#pragma clang diagnostic pop

        // Runs right before the single-player walk is called, with the
        // achievement manager in eax.
        struct GrantMultiplayer {
            [[maybe_unused]] static constexpr std::string_view name = "AchievementSync";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (!games::tr::tr2013::registry().enabled<Tag>()) {
                    return;
                }
                auto      *manager = reinterpret_cast<void *>(regs.eax);
                const auto profile = mem::read<std::uintptr_t>(regs.eax);
                const auto table   = mem::read<std::uintptr_t>(g_table_ptr);
                if (profile == 0 || table == 0) {
                    return;
                }
                const auto count   = mem::read<std::uint32_t>(table + k_mp_count_offset);
                const auto entries = mem::read<std::uintptr_t>(table + k_mp_entries_offset);

                std::uint32_t granted = 0;
                for (std::uint32_t i = 0; i < count && i < k_mp_flags_size; ++i) {
                    if (mem::read<std::uint8_t>(profile + k_mp_flags_offset + i) == 0) {
                        continue;
                    }
                    const auto *entry =
                        reinterpret_cast<const void *>(entries + (i * k_entry_size));
                    mem::invoke<GrantFn>(g_grant, manager, entry);
                    ++granted;
                }
                logger::get()->debug(
                    "TR2013 AchievementSyncHook: passed {} flagged multiplayer achievements to the store",
                    granted);
            }
        };
    } // namespace

    auto HookTraits<Tag>::install(const Addrs &addrs) -> bool {
        const auto grant_call = addrs.achievement_grant_call.value();
        auto       grant      = mem::insn::branch_target(grant_call);
        if (!grant) {
            logger::get()->error("TR2013 AchievementSyncHook: expected a call at 0x{:X}",
                                 grant_call);
            return false;
        }
        g_grant = *grant;
        g_table_ptr =
            mem::read<std::uintptr_t>(addrs.achievement_count.value() + k_table_operand_offset);

        auto addr   = addrs.achievement_resync.value();
        auto result = mem::hook::make<GrantMultiplayer>(addr);
        if (!result) {
            logger::get()->error("TR2013 AchievementSyncHook: {}", result.error());
            return false;
        }
        g_hook = std::move(*result);

        logger::get()->info("TR2013 AchievementSyncHook: installed at 0x{:X}", addr);
        return true;
    }
} // namespace hooks
