#include "games/tr/2013/hooks/achievement_sync.hpp"

#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <ranges>
#include <string_view>
#include <utility>

#include "core/logger.hpp"

#include "core/mem/call.hpp"
#include "core/mem/hook.hpp"
#include "core/mem/insn.hpp"
#include "core/mem/write.hpp"

#include "games/tr/2013/registry.hpp"
#include "games/tr/2013/structs.hpp"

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

        // grant(profile, entry); skips entries without a store achievement.
        using GrantFn = void __thiscall(games::tr::tr2013::PlayerProfile          *profile,
                                        const games::tr::tr2013::AchievementEntry *entry);

        using games::tr::tr2013::AchievementEntry;
        using games::tr::tr2013::AchievementTable;
        using games::tr::tr2013::PlayerProfile;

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

        // Runs right before the single-player walk is called, with the player
        // profile in eax.
        struct GrantMultiplayer {
            [[maybe_unused]] static constexpr std::string_view name = "AchievementSync";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (!games::tr::tr2013::registry().enabled<Tag>()) {
                    return;
                }
                auto       *player  = reinterpret_cast<PlayerProfile *>(regs.eax);
                const auto *profile = player->data;
                const auto *table   = mem::read<const AchievementTable *>(g_table_ptr);
                if (profile == nullptr || table == nullptr || table->mp_entries == nullptr) {
                    return;
                }
                const auto entries = mem::span_at<const AchievementEntry>(
                    reinterpret_cast<std::uintptr_t>(table->mp_entries),
                    std::min<std::size_t>(table->mp_count, profile->mp_flags.size()));

                std::uint32_t granted = 0;
                for (const auto [flag, entry] : std::views::zip(profile->mp_flags, entries)) {
                    if (flag == 0) {
                        continue;
                    }
                    mem::invoke<GrantFn>(g_grant, player, &entry);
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
