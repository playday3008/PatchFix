#pragma once

#include <cstddef>
#include <cstdint>

#include <array>

namespace games::tr::tr2013 {
    struct NxSettingsImpl;

    /// The game shell, RTTI `cdc::PCGameShell` (0x7E0 bytes, ctor `sub_53B4C0`), kept in
    /// `dword_147B3B0`. Its vtable is `PCGameShellVtable`. Left opaque.
    struct PCGameShell;

    /// Vtable of `cdc::PCGameShell`. Not fully mapped: only the slot the cinematic camera calls.
    struct PCGameShellVtable {
        /// GetAspectRatio(): the shell's aspect ratio, returned in st(0). The method is
        /// __thiscall; __fastcall with an unused edx matches it.
        using GetAspectRatio = float(__fastcall *)(PCGameShell *self, void *edx);

        std::array<const void *, 2> _pad00;
        GetAspectRatio              get_aspect_ratio; ///< +0x08
    };
    static_assert(0x08 == offsetof(PCGameShellVtable, get_aspect_ratio));

    /// Scaleform movie interface, RTTI `IScaleformMovieInstance`; the UI creates either a
    /// `ScaleformMovieInstance` (`sub_AC2E50`) or a `ScaleformChildMovieInstance` (`sub_AC2AD0`).
    /// Left opaque.
    struct IScaleformMovieInstance;

    /// Vtable of `nx::NxSettingsImpl` (interface `nx::INxSettings`). Not fully mapped: only the int
    /// accessors are named. They take a value name and a category, which indexes the subkey table
    /// {"" (root), "Graphics", "VR", "Input", "Eyetracking"} under
    /// HKCU/Software/Crystal Dynamics/Tomb Raider. The methods are __thiscall; __fastcall with an
    /// unused edx matches them: this in ecx, callee pops the rest.
    struct NxSettingsVtable {
        /// get_int_or_default(name, category, out, default): get_int, and on a miss stores
        /// `*default` to `*out` and writes it back through set_int.
        using GetIntOrDefault = bool(__fastcall *)(NxSettingsImpl *self,
                                                   void           *edx,
                                                   const char     *name,
                                                   int             category,
                                                   int            *out,
                                                   const int      *fallback);
        /// get_int(name, category, out): the cached value, or the registry value, which it caches.
        using GetInt = bool(__fastcall *)(
            NxSettingsImpl *self, void *edx, const char *name, int category, int *out);
        /// set_int(name, category, value): writes the registry value and updates the cache.
        using SetInt = bool(__fastcall *)(
            NxSettingsImpl *self, void *edx, const char *name, int category, int value);

        std::array<const void *, 10> _pad00;
        GetIntOrDefault              get_int_or_default; ///< +0x28
        GetInt                       get_int;            ///< +0x2C
        std::array<const void *, 4>  _pad30;
        SetInt                       set_int; ///< +0x40
    };
    static_assert(0x28 == offsetof(NxSettingsVtable, get_int_or_default));
    static_assert(0x2C == offsetof(NxSettingsVtable, get_int));
    static_assert(0x40 == offsetof(NxSettingsVtable, set_int));

    /// Settings object, RTTI `nx::NxSettingsImpl`, returned by the game's settings getter and
    /// allocated with 0x10 bytes by its factory (`sub_CF7E10`).
    struct NxSettingsImpl {
        const NxSettingsVtable     *vtable; ///< +0x00
        std::array<std::byte, 0x04> _pad04;
        /// +0x08. MSVC `std::map` of cached values (head node, then size), keyed by name and
        /// category; get_int and set_int keep the int at node +0x28.
        std::array<std::byte, 0x08> value_cache;
    };
    static_assert(0x00 == offsetof(NxSettingsImpl, vtable));
    static_assert(0x08 == offsetof(NxSettingsImpl, value_cache));
    static_assert(0x10 == sizeof(NxSettingsImpl));

    /// Camera state the gameplay camera controllers fill every frame, through the pointer at
    /// controller +0x140, and the camera finalize turns into the frustum. No RTTI; named by role.
    /// Not fully mapped.
    struct CameraState {
        std::array<std::byte, 0xA0> _pad00;
        float                       vertical_fov; ///< +0xA0, radians
    };
    static_assert(0xA0 == offsetof(CameraState, vertical_fov));

    /// Entry of the achievement lists, 76 bytes; the grant step (`sub_9A79D0`, reached through
    /// `sub_9AA4C0`) and the single-player resync walk (`sub_9A67F0`) read it. Not fully mapped.
    struct AchievementEntry {
        std::int16_t                name_string_id;        ///< +0x00, localized title
        std::int16_t                description_string_id; ///< +0x02, localized description
        std::array<std::byte, 0x08> _pad04;
        /// +0x0C. Index into `LocalPlayerProfileData::new_markers`; 0xFFFF for none.
        std::uint16_t               new_marker_index;
        std::array<std::byte, 0x02> _pad0e;
        /// +0x10. Store achievement id; 131 means the entry has none and the grant skips it.
        std::int32_t                xbox_achievement_id;
        std::array<std::byte, 0x0C> _pad14;
        /// +0x20. Progress counter value at which the single-player walk counts it as earned.
        std::uint32_t               progress_target;
        std::array<std::byte, 0x10> _pad24;
        /// +0x34. Case-folded hash of "achievement:<name>", matched by the lookup by name
        /// (`sub_72B830`).
        std::uint32_t               name_hash;
        std::array<std::byte, 0x14> _pad38;
    };
    static_assert(0x00 == offsetof(AchievementEntry, name_string_id));
    static_assert(0x02 == offsetof(AchievementEntry, description_string_id));
    static_assert(0x0C == offsetof(AchievementEntry, new_marker_index));
    static_assert(0x10 == offsetof(AchievementEntry, xbox_achievement_id));
    static_assert(0x20 == offsetof(AchievementEntry, progress_target));
    static_assert(0x34 == offsetof(AchievementEntry, name_hash));
    static_assert(0x4C == sizeof(AchievementEntry));

    /// Head of a general game-data block loaded from a resource; the achievement lists are two of
    /// its tables. `sub_72E360` returns `sp_count` or `mp_count`, and `sub_72B7F0` indexes
    /// `sp_entries` or `mp_entries`. Not fully mapped: other readers of the same object reach at
    /// least +0x9C.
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

    /// Profile data, RTTI `LocalPlayerProfileData` (base `PlayerProfileData`), 0x2338 bytes,
    /// created in `sub_9A4AF0`. The base embeds `ServerDataSet` subobjects from +0xB34; the
    /// achievement one sits at +0xCE8. Not fully mapped.
    struct LocalPlayerProfileData {
        std::array<std::byte, 0x0CF0> _pad0000;
        std::uint64_t                 sp_achievement_bits;    ///< +0x0CF0, store bits awarded
        std::uint64_t                 mp_achievement_bits;    ///< +0x0CF8, store bits awarded
        std::uint8_t                  achievement_bits_dirty; ///< +0x0D00, set on award
        std::array<std::byte, 0x0153> _pad0d01;
        /// +0x0E54. Menu "new" marker per achievement, set on award.
        std::array<std::uint8_t, 0x200> new_markers;
        std::array<std::byte, 0x04>     _pad1054;
        std::array<std::uint8_t, 0x200> sp_flags; ///< +0x1058, one earned byte per achievement
        std::array<std::uint8_t, 0x200> mp_flags; ///< +0x1258, one earned byte per achievement
        std::array<std::byte, 0x0ADC>   _pad1458;
        std::int32_t                    player_index; ///< +0x1F34, the owning profile's player
        std::array<std::byte, 0x0400>   _pad1f38;
    };
    static_assert(0x0CF0 == offsetof(LocalPlayerProfileData, sp_achievement_bits));
    static_assert(0x0CF8 == offsetof(LocalPlayerProfileData, mp_achievement_bits));
    static_assert(0x0D00 == offsetof(LocalPlayerProfileData, achievement_bits_dirty));
    static_assert(0x0E54 == offsetof(LocalPlayerProfileData, new_markers));
    static_assert(0x1058 == offsetof(LocalPlayerProfileData, sp_flags));
    static_assert(0x1258 == offsetof(LocalPlayerProfileData, mp_flags));
    static_assert(0x1F34 == offsetof(LocalPlayerProfileData, player_index));
    static_assert(0x2338 == sizeof(LocalPlayerProfileData));

    /// Per-player profile (`sub_9A4AF0`); no vtable, so no RTTI, named from its
    /// `Callback2P<PlayerProfile, ...>` members. Its size differs between builds (0x4B0 Epic,
    /// 0x4B8 Steam). Not fully mapped.
    struct PlayerProfile {
        LocalPlayerProfileData *data;         ///< +0x00
        std::int32_t            player_index; ///< +0x04
    };
    static_assert(0x00 == offsetof(PlayerProfile, data));
    static_assert(0x04 == offsetof(PlayerProfile, player_index));

    /// Request the Steam cloud save thread (`sub_A3F9B0`; GOG `sub_9F8D20`) works on, its thread
    /// parameter. It has no RTTI of its own: it is the member at `SteamSave` +0x08, cleared and
    /// filled by `sub_A3F5A0` (GOG `sub_9F9210`) before each request.
    struct CloudSaveRequest {
        /// +0x00. Bit 0 write, bit 1 read, bit 2 the third remote-storage operation.
        std::uint8_t           op_flags;
        std::array<char, 0x43> file_name;  ///< +0x01, "profile.dat", "lastcamp.dat", "saveN.dat"
        void                  *state;      ///< +0x44, source on write, destination on read
        void                  *slot_info;  ///< +0x48, 40-byte slot info, null for the profile
        std::uint32_t          state_size; ///< +0x4C, game state bytes
        std::uint32_t          slot_info_size; ///< +0x50, trailing slot info bytes
        /// +0x54. 0 profile, 1-99 save slots, 101+ slot + 100, 201 and 202 the last checkpoint.
        std::int32_t slot;
    };
    static_assert(0x00 == offsetof(CloudSaveRequest, op_flags));
    static_assert(0x01 == offsetof(CloudSaveRequest, file_name));
    static_assert(0x44 == offsetof(CloudSaveRequest, state));
    static_assert(0x48 == offsetof(CloudSaveRequest, slot_info));
    static_assert(0x4C == offsetof(CloudSaveRequest, state_size));
    static_assert(0x50 == offsetof(CloudSaveRequest, slot_info_size));
    static_assert(0x54 == offsetof(CloudSaveRequest, slot));
    static_assert(0x58 == sizeof(CloudSaveRequest));

    /// Steam cloud save, RTTI `SteamSave`, 0x64 bytes. Steam and GOG builds (GOG through its
    /// Steam API layer); the Epic build saves through `LocalSave` instead. Not fully mapped.
    struct SteamSave {
        const void                 *vtable; ///< +0x00
        std::array<std::byte, 0x04> _pad04;
        CloudSaveRequest            request; ///< +0x08
        std::array<std::byte, 0x04> _pad60;
    };
    static_assert(0x00 == offsetof(SteamSave, vtable));
    static_assert(0x08 == offsetof(SteamSave, request));
    static_assert(0x64 == sizeof(SteamSave));

    /// Shows UI highlight notifications through Scaleform movie 9, calling its
    /// `_root.UIHighlight` function. RTTI `NotificationDisplayManager`, base
    /// `cdc::NotificationDisplayManagerBase`, 0x34 bytes; vtable slot 8 releases the movie
    /// (`sub_AB0030`). Not fully mapped.
    struct NotificationDisplayManager {
        /// Embedded input veto, RTTI
        /// `NotificationDisplayManager::NotificationDisplayManagerInputActionVeto`; only its
        /// vtable.
        struct InputActionVeto {
            const void *vtable; ///< +0x00
        };
        static_assert(0x00 == offsetof(InputActionVeto, vtable));
        static_assert(0x04 == sizeof(InputActionVeto));

        std::array<std::byte, 0x14> _pad00;
        /// +0x14. Notification being shown (a base field); its +0x04 says whether it takes the
        /// mouse lock.
        const void                 *current;
        std::array<std::byte, 0x0C> _pad18;
        /// +0x24. Registered with the input system while a notification shows.
        InputActionVeto             input_veto;
        std::uint8_t                input_veto_registered; ///< +0x28
        std::array<std::byte, 0x03> _pad29;
        IScaleformMovieInstance    *movie;            ///< +0x2C, Scaleform movie 9
        std::int32_t                saved_mouse_mode; ///< +0x30, mode saved when it took the lock
    };
    static_assert(0x14 == offsetof(NotificationDisplayManager, current));
    static_assert(0x24 == offsetof(NotificationDisplayManager, input_veto));
    static_assert(0x28 == offsetof(NotificationDisplayManager, input_veto_registered));
    static_assert(0x2C == offsetof(NotificationDisplayManager, movie));
    static_assert(0x30 == offsetof(NotificationDisplayManager, saved_mouse_mode));
    static_assert(0x34 == sizeof(NotificationDisplayManager));
} // namespace games::tr::tr2013
