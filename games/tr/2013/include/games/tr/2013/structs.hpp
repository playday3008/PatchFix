#pragma once

#include <cstddef>
#include <cstdint>

#include <array>

namespace games::tr::tr2013 {
    /// Vtable of `nx::NxSettingsImpl` (interface `nx::INxSettings`). Not fully mapped: only the
    /// slots the plugin calls are named.
    struct NxSettingsVtable {
        /// __thiscall set_int(name, category, value), which writes
        /// HKCU/Software/Crystal Dynamics/Tomb Raider/<category> and updates the cached value.
        /// Category 0 is the root key. __fastcall with an unused edx matches it: this in ecx,
        /// callee pops the rest.
        using SetInt =
            bool(__fastcall *)(void *self, void *edx, const char *name, int category, int value);

        std::array<const void *, 16> _pad00;
        SetInt                       set_int; ///< +0x40
    };
    static_assert(0x40 == offsetof(NxSettingsVtable, set_int));

    /// Settings object, RTTI `nx::NxSettingsImpl`, returned by the game's settings getter. Not
    /// fully mapped.
    struct NxSettingsImpl {
        const NxSettingsVtable *vtable; ///< +0x00
    };
    static_assert(0x00 == offsetof(NxSettingsImpl, vtable));

    /// Entry of the achievement table, 76 bytes; the grant step (`sub_9A79D0`, reached through
    /// `sub_9AA4C0`) reads it. Not fully mapped.
    struct AchievementEntry {
        std::array<std::byte, 0x4C> _raw;
    };
    static_assert(0x4C == sizeof(AchievementEntry));

    /// Achievement table header, loaded from game data. `sub_72E360` returns `sp_count` or
    /// `mp_count`, and `sub_72B7F0` indexes `sp_entries` or `mp_entries`. Not fully mapped: other
    /// getters read the same object up to at least +0x40.
    struct AchievementTable {
        std::uint32_t           sp_count;   ///< +0x00
        const AchievementEntry *sp_entries; ///< +0x04
        std::uint32_t           mp_count;   ///< +0x08
        const AchievementEntry *mp_entries; ///< +0x0C
    };
    static_assert(0x00 == offsetof(AchievementTable, sp_count));
    static_assert(0x04 == offsetof(AchievementTable, sp_entries));
    static_assert(0x08 == offsetof(AchievementTable, mp_count));
    static_assert(0x0C == offsetof(AchievementTable, mp_entries));

    /// Profile the achievement manager points at, RTTI `LocalPlayerProfileData` (base
    /// `PlayerProfileData`), built in `sub_9A4AF0`: one earned flag byte per achievement,
    /// single-player then multiplayer (`sub_9A7C70`). Not fully mapped.
    struct LocalPlayerProfileData {
        std::array<std::byte, 0x1058>   _pad0000;
        std::array<std::uint8_t, 0x200> sp_flags; ///< +0x1058
        std::array<std::uint8_t, 0x200> mp_flags; ///< +0x1258
    };
    static_assert(0x1058 == offsetof(LocalPlayerProfileData, sp_flags));
    static_assert(0x1258 == offsetof(LocalPlayerProfileData, mp_flags));

    /// Request the Steam cloud save thread (`sub_A3F9B0`, started by `SteamCloudHelper`
    /// `sub_A3F5A0`) works on, its thread parameter. The game has no RTTI for it. Not fully
    /// mapped.
    struct CloudSaveRequest {
        std::array<std::byte, 0x4C> _pad00;
        std::uint32_t               state_size;     ///< +0x4C, game state bytes
        std::uint32_t               slot_info_size; ///< +0x50, trailing slot info bytes
    };
    static_assert(0x4C == offsetof(CloudSaveRequest, state_size));
    static_assert(0x50 == offsetof(CloudSaveRequest, slot_info_size));

    /// Shows the `_root.UIHighlight` notification movie. RTTI `NotificationDisplayManager`, base
    /// `cdc::NotificationDisplayManagerBase`; vtable slot 8 releases the movie (`sub_AB0030`).
    /// Not fully mapped.
    struct NotificationDisplayManager {
        std::array<std::byte, 0x30> _pad00;
        std::int32_t                saved_mouse_mode; ///< +0x30, mode saved when it took the lock
    };
    static_assert(0x30 == offsetof(NotificationDisplayManager, saved_mouse_mode));
} // namespace games::tr::tr2013
