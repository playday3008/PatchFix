#pragma once

#include <cstdint>

#include <array>
#include <optional>
#include <string_view>

#include "games/game_data.hpp"

namespace games::tr {
    /// Game tag for Tomb Raider (2013), the 32-bit `TombRaider.exe`.
    struct TR2013 {};
} // namespace games::tr

namespace games {
    template<>
    struct game_data<tr::TR2013> {
        static constexpr std::string_view name     = "Tomb Raider (2013)"; ///< Display name.
        static constexpr std::string_view exe_name = "TombRaider.exe";     ///< Host executable.

        /// Code addresses resolved from `scan_entries` at startup, one per signature.
        struct ResolvedAddresses {
            /// Second opcode byte of the `jge` in `cmp eax, 2; jge` that skips a Scaleform movie's
            /// per-frame layout update from its third run on.
            std::optional<std::uintptr_t> movie_layout_gate;
            /// The `jz` that skips the camera shake rotation/position offset in the regular camera
            /// finalize.
            std::optional<std::uintptr_t> shake_finalize_rot_gate;
            /// The `jz` that skips adding the camera shake FOV pulse to the projection FOV in the
            /// regular camera finalize.
            std::optional<std::uintptr_t> shake_finalize_fov_gate;
            /// The `jz` that skips the camera shake rotation/position offset in the cutscene bone
            /// camera.
            std::optional<std::uintptr_t> shake_bone_rot_gate;
            /// The `jz` that skips the camera shake FOV pulse in the cutscene bone camera.
            std::optional<std::uintptr_t> shake_bone_fov_gate;
            /// The instruction just before the cinematic camera's `call eax` to
            /// `PCGameShell::GetAspectRatio`, with the vtable entry in `eax`.
            std::optional<std::uintptr_t> cinematic_aspect_call;
            /// The `movss [eax+0xA0], xmm1` where the free third-person camera stores its vertical
            /// FOV.
            std::optional<std::uintptr_t> fov_exploration_store;
            /// The `movss [eax+0xA0], xmm0` where the aiming camera stores its vertical FOV.
            std::optional<std::uintptr_t> fov_aim_store;
            /// The `movss [eax+0xA0], xmm0` where the scripted gameplay camera stores its vertical
            /// FOV.
            std::optional<std::uintptr_t> fov_force_store;
            /// The `movss [eax+0xA0], xmm0` where the set-piece camera anchored to a point or path
            /// stores its vertical FOV.
            std::optional<std::uintptr_t> fov_anchored_store;
            /// Entry of the engine's per-frame timestep, which samples `QueryPerformanceCounter`
            /// and averages the last six frame deltas.
            std::optional<std::uintptr_t> frame_timestep;
            /// The fall-through of the options menu's `je` that skips the apply when the voice
            /// language is unchanged, with the new language id in `ebx`. Non-Steam builds only.
            std::optional<std::uintptr_t> vo_menu_apply;
            /// A `call` to the function that returns the settings object
            /// (`nx::NxSettingsImpl`); the hook reads the call target.
            std::optional<std::uintptr_t> settings_getter_call;
            /// Just after the options menu loads `edx` with the text-language list head to map the
            /// current language to a dropdown row.
            std::optional<std::uintptr_t> vo_menu_row_lookup;
            /// Just after the options menu calls the voice bigfile existence check for language id
            /// `esi`, with the result in `al`.
            std::optional<std::uintptr_t> vo_menu_list_check;
            /// The absolute address operand of the `cmp byte ptr [flag], 0` that picks the
            /// `Japanese` bigfile subdirectory.
            std::optional<std::uintptr_t> vo_japanese_dir_flag;
            /// Just after the cloud save read inflates a save, with the result in `eax`. Steam
            /// and GOG builds only.
            std::optional<std::uintptr_t> cloud_inflate_result;
            /// Just after the 5-byte `call` to zlib `uncompress` in the local save read, with the
            /// result in `eax`. Epic build only.
            std::optional<std::uintptr_t> save_inflate_result;
            /// Entry of the UI highlight's movie release (`NotificationDisplayManager` vtable slot
            /// 8), with the manager in `ecx`.
            std::optional<std::uintptr_t> highlight_release;
            /// Entry of the `__cdecl` mouse mode setter `(mode, lock)`, which starts by testing the
            /// lock flag.
            std::optional<std::uintptr_t> mouse_mode_set;
            /// Entry of the function that clears the mouse mode lock and applies a mode queued
            /// while it was held, returning false when no different mode was queued.
            std::optional<std::uintptr_t> mouse_mode_unlock;
            /// Just before the call that unlocks the profile's flagged single-player achievements
            /// in the store when progress is applied, with the `PlayerProfile` in `eax`.
            std::optional<std::uintptr_t> achievement_resync;
            /// The award's `call` to the `__thiscall` grant `(profile, entry)`, which unlocks an
            /// achievement table entry in the store; the hook reads the call target.
            std::optional<std::uintptr_t> achievement_grant_call;
            /// Entry of the function returning the number of achievements in a list, which starts
            /// by loading the achievement table pointer.
            std::optional<std::uintptr_t> achievement_count;
        };

        // clang-format off
        static constexpr auto scan_entries = std::to_array<ScanEntry<ResolvedAddresses>>({
            {.name="MOVIE_LAYOUT_GATE",           .field=&ResolvedAddresses::movie_layout_gate,       .offset=0x0A, .bytes="8B 87 CC 00 00 00 83 F8 02 0F 8D ? ? ? ? 8B 4F 48 40 89 87 CC 00 00 00"},
            {.name="SHAKE_FINALIZE_ROT_GATE",     .field=&ResolvedAddresses::shake_finalize_rot_gate, .offset=0x09, .bytes="8B CF E8 ? ? ? ? 84 C0 74 1A 56 8D 86 90 00 00 00 8B CF 50"},
            {.name="SHAKE_FINALIZE_ROT_GATE_GOG", .field=&ResolvedAddresses::shake_finalize_rot_gate, .offset=0x09, .bytes="8B CF E8 ? ? ? ? 84 C0 74 14 56 53 8B CF E8"},
            {.name="SHAKE_FINALIZE_FOV_GATE",     .field=&ResolvedAddresses::shake_finalize_fov_gate, .offset=0x09, .bytes="8B CF E8 ? ? ? ? 84 C0 74 13 8B CF E8 ? ? ? ? D8 86 A0 00 00 00"},
            {.name="SHAKE_BONE_ROT_GATE",         .field=&ResolvedAddresses::shake_bone_rot_gate,     .offset=0x0A, .bytes="80 BF C0 01 00 00 00 8B 73 0C 74 ? 33 C9 8D 86 C8 00 00 00 F6 00 01"},
            {.name="SHAKE_BONE_ROT_GATE_GOG",     .field=&ResolvedAddresses::shake_bone_rot_gate,     .offset=0x07, .bytes="80 BE C0 01 00 00 00 74 ? 33 C0 8D 8B C8 00 00 00 8D 64 24 00 F6 01 01"},
            {.name="SHAKE_BONE_FOV_GATE",         .field=&ResolvedAddresses::shake_bone_fov_gate,     .offset=0x07, .bytes="80 BF C0 01 00 00 00 74 ? 33 C9 8D 86 C8 00 00 00 F6 00 01 75 ? 41 05 C0 00 00 00 83 F9 10 7C F0 EB ? 8B 4B 0C 8B B7 40 01 00 00 E8"},
            {.name="SHAKE_BONE_FOV_GATE_GOG",     .field=&ResolvedAddresses::shake_bone_fov_gate,     .offset=0x07, .bytes="80 BE C0 01 00 00 00 74 ? 33 C0 8D 8B C8 00 00 00 F6 01 01 75 ? 40 81 C1 C0 00 00 00 83 F8 10 7C EF EB ? 8B BE 40 01 00 00 8B CB E8"},
            {.name="CINEMATIC_ASPECT_CALL",       .field=&ResolvedAddresses::cinematic_aspect_call,   .offset=0x0B, .bytes="8B 06 8B CE F2 0F 5A C0 8B 40 08 F3 0F 11 45 EC FF D0 F3 0F 10 45 EC F3 0F 11 45 EC D8 7D EC"},
            {.name="CINEMATIC_ASPECT_CALL_GOG",   .field=&ResolvedAddresses::cinematic_aspect_call,   .offset=0x0A, .bytes="D9 84 24 ? ? ? ? 8B 50 08 D9 9C 24 ? ? ? ? 8B CF FF D2 D8 BC 24"},
            {.name="FOV_EXPLORATION_STORE",       .field=&ResolvedAddresses::fov_exploration_store,   .offset=0x0C, .bytes="F3 0F 59 8F 58 05 00 00 F3 0F 58 C8 F3 0F 11 88 A0 00 00 00"},
            {.name="FOV_EXPLORATION_STORE_GOG",   .field=&ResolvedAddresses::fov_exploration_store,   .offset=0x18, .bytes="D8 8E 58 05 00 00 D9 86 5C 05 00 00 DE CA DE C1 D9 5C 24 ? D9 44 24 ? D9 99 A0 00 00 00"},
            {.name="FOV_AIM_STORE",               .field=&ResolvedAddresses::fov_aim_store,           .offset=0x0B, .bytes="8B 86 40 01 00 00 F3 0F 10 45 F4 F3 0F 11 80 A0 00 00 00 8B 86 40 01 00 00"},
            {.name="FOV_AIM_STORE_GOG",           .field=&ResolvedAddresses::fov_aim_store,           .offset=0x0A, .bytes="D9 44 24 ? 8B 86 40 01 00 00 D9 98 A0 00 00 00 8B 8E 40 01 00 00 D9 44 24 ? D9 99 A4 00 00 00"},
            {.name="FOV_FORCE_STORE",             .field=&ResolvedAddresses::fov_force_store,         .offset=0x0B, .bytes="8B 86 40 01 00 00 F3 0F 10 45 C8 F3 0F 11 80 A0 00 00 00 0F 28 55 B0"},
            {.name="FOV_FORCE_STORE_GOG",         .field=&ResolvedAddresses::fov_force_store,         .offset=0x18, .bytes="8B 96 40 01 00 00 0F 28 44 24 ? 0F 29 82 90 00 00 00 8B 86 40 01 00 00 D9 98 A0 00 00 00 0F 28 4C 24 ?"},
            {.name="FOV_ANCHORED_STORE",          .field=&ResolvedAddresses::fov_anchored_store,      .offset=0x05, .bytes="F3 0F 10 45 FC F3 0F 11 80 A0 00 00 00 33 C0 38 86 78 01 00 00"},
            {.name="FOV_ANCHORED_STORE_GOG",      .field=&ResolvedAddresses::fov_anchored_store,      .offset=0x06, .bytes="8B 8E 40 01 00 00 D9 99 A0 00 00 00 0F B6 96 78 01 00 00"},
            {.name="FRAME_TIMESTEP",              .field=&ResolvedAddresses::frame_timestep,          .offset=0x00, .bytes="55 8B EC 83 EC 10 F7 05 ? ? ? ? 00 00 00 10 56 57 0F 85 ? ? ? ? 53 E8"},
            {.name="FRAME_TIMESTEP_GOG",          .field=&ResolvedAddresses::frame_timestep,          .offset=0x00, .bytes="83 EC 10 53 33 DB F7 05 ? ? ? ? 00 00 00 10 56 0F 85 ? ? ? ? 55 57 E8"},
            // Non-Steam builds only (checked on Epic): the Steam build takes its voice language from the Steam client and has no VOLanguage setting.
            {.name="VO_MENU_APPLY",        .field=&ResolvedAddresses::vo_menu_apply,        .offset=0x0F, .bytes="8B 9E F0 14 00 00 E8 ? ? ? ? 3B D8 74 ? 8B 86 EC 14 00 00 50 53 50 E8 ? ? ? ? 0F B7 86 F0 14 00 00"},
            {.name="SETTINGS_GETTER_CALL", .field=&ResolvedAddresses::settings_getter_call, .offset=0x07, .bytes="C7 45 FC FF FF FF FF E8 ? ? ? ? 8D 4D FC 51 8D 4D F8 8B 10 51 6A 00 68 ? ? ? ? 8B C8 FF 52 28 66 8B 45 F8"},
            {.name="VO_MENU_LIST_CHECK",   .field=&ResolvedAddresses::vo_menu_list_check,   .offset=0x0B, .bytes="33 FF 83 CE FF 56 E8 ? ? ? ? 83 C4 04 84 C0 74 ? 8B C7 89 75 F8"},
            {.name="VO_JAPANESE_DIR_FLAG", .field=&ResolvedAddresses::vo_japanese_dir_flag, .offset=0x0A, .bytes="8B 45 08 83 F8 05 74 ? 80 3D ? ? ? ? 00 BE ? ? ? ? 74 ? BE"},
            {.name="VO_MENU_ROW_LOOKUP",   .field=&ResolvedAddresses::vo_menu_row_lookup,   .offset=0x06, .bytes="8B 97 F4 14 00 00 89 45 FC 8B 0A 3B CA 74 ? 8B 41 0C 3B 45 08 75 ? 83 FE 1D 74 ? 3B 45 FC 75 ? 83 FE 1E 74"},
            // Steam and GOG builds only: cloud save files (GOG through its Steam API layer).
            {.name="CLOUD_INFLATE_RESULT",     .field=&ResolvedAddresses::cloud_inflate_result, .offset=0x00, .bytes="83 C4 10 85 C0 75 ? 8B 47 54 83 F8 64 7C ? 3D C9 00 00 00 74 ? FF 77 50 8B 47 4C 03 C6 50 FF 77 48 E8"},
            {.name="CLOUD_INFLATE_RESULT_GOG", .field=&ResolvedAddresses::cloud_inflate_result, .offset=0x00, .bytes="83 C4 10 85 C0 75 ? 8B 46 54 83 F8 64 7C ? 3D C9 00 00 00 74 ? 8B 4E 4C 8B 46 50 03 4C 24 ? 8B 56 48"},
            // Epic build only: local save files.
            {.name="SAVE_INFLATE_RESULT",    .field=&ResolvedAddresses::save_inflate_result,    .offset=0x10, .bytes="FF 75 F8 8D 45 F4 56 50 FF 77 54 E8 ? ? ? ? 83 C4 10 85 C0 74 02 32 DB"},
            {.name="HIGHLIGHT_RELEASE",      .field=&ResolvedAddresses::highlight_release,      .offset=0x00, .bytes="56 8B F1 8B 4E ? 85 C9 74 ? 8B 01 6A ? FF 10 C7 46 ? ? ? ? ? C7 05"},
            {.name="MOUSE_MODE_SET",         .field=&ResolvedAddresses::mouse_mode_set,         .offset=0x00, .bytes="55 8B EC 80 3D ? ? ? ? ? 75 ? 83 3D"},
            {.name="MOUSE_MODE_UNLOCK",      .field=&ResolvedAddresses::mouse_mode_unlock,      .offset=0x00, .bytes="A1 ? ? ? ? C6 05 ? ? ? ? ? 3B 05"},
            {.name="ACHIEVEMENT_RESYNC",     .field=&ResolvedAddresses::achievement_resync,     .offset=0x0F, .bytes="8B 0D ? ? ? ? E8 ? ? ? ? 85 C0 74 08 53 8B C8 E8 ? ? ? ? 5F 5E 5B 5D C2 08 00"},
            {.name="ACHIEVEMENT_GRANT_CALL", .field=&ResolvedAddresses::achievement_grant_call, .offset=0x03, .bytes="56 8B CF E8 ? ? ? ? 80 7D 10 00 74 30 8B 0F 0F B7 46 0C"},
            {.name="ACHIEVEMENT_COUNT",      .field=&ResolvedAddresses::achievement_count,      .offset=0x00, .bytes="55 8B EC A1 ? ? ? ? 85 C0 74 16 8B 4D 08 83 E9 00 74 0A 83 E9 01 75 09 8B 40 08 5D C3 8B 00 5D C3 33 C0 5D C3"},
        });
        // clang-format on
    };
} // namespace games
