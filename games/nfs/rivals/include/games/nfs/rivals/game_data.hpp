#pragma once

#include <cstdint>

#include <array>
#include <optional>
#include <string_view>

#include "games/game_data.hpp"

namespace games::nfs {
    /// Game tag for Need for Speed Rivals, the 64-bit `NFS14.exe` (v1.4.0.0).
    struct Rivals {};
} // namespace games::nfs

namespace games {
    template<>
    struct game_data<nfs::Rivals> {
        static constexpr std::string_view name     = "Need for Speed Rivals"; ///< Display name.
        static constexpr std::string_view exe_name = "NFS14.exe";             ///< Host executable.

        /// EA's DRM wrapper decrypts `.text` and the data sections at runtime, before the original
        /// entry point runs.
        static constexpr bool drm_encrypted = true;

        /// Code addresses resolved from `scan_entries` at startup, one per signature.
        struct ResolvedAddresses {
            /// In the SettingsManager's apply-from-Lua function, the `mov rcx, rax` right after
            /// the settings object's `getType()` call, with the TypeInfo in `rax` and the object
            /// in `rsi`, just before the reflection applier runs. The function's merge point
            /// after the apply lies at `+0x67` from here.
            std::optional<std::uintptr_t> settings_apply_typed;
            /// `lea rdx, ClientSettings TypeInfo; mov rcx, [SettingsManager]; call getter;
            /// mov [cache], rax`.
            std::optional<std::uintptr_t> client_settings_ref;
            /// The same four instructions for GameTimeSettings.
            std::optional<std::uintptr_t> gametime_settings_ref;
            /// `mov rcx, [SettingsManager]; lea rdx, DxDisplaySettings TypeInfo; call getter;
            /// mov [cache], rax`; the settings registered as `RenderDevice`.
            std::optional<std::uintptr_t> renderdevice_settings_ref;
            /// In the main update, the `movsd xmm8, 1.0` just before `cmp [rsi+22h], r14b` picks
            /// the simulation timer's scale from the paused flag, with the main object in `rsi`.
            std::optional<std::uintptr_t> main_pause_scale;
            /// Entry of `SoundPauseEntity::onEvent(entity, event)`, which loads the audio manager
            /// global at `+9`.
            std::optional<std::uintptr_t> sound_pause_event;
            /// Entry of `ClientRaceVehicleComponent::onFrameInterpolationUpdate(component, info)`.
            std::optional<std::uintptr_t> rvc_frame_interpolation_update;
            /// Entry of the `ClientUIScreenEffectEntity` updater's `postQueryUpdate(updater,
            /// info)`.
            std::optional<std::uintptr_t> screen_effect_post_query_update;
        };

        // clang-format off
        static constexpr auto scan_entries = std::to_array<ScanEntry<ResolvedAddresses>>({
            {.name="SETTINGS_APPLY_TYPED",      .field=&ResolvedAddresses::settings_apply_typed,      .offset=0x15, .bytes="48 8B 72 08 48 8B 7C 24 60 48 83 E7 FC 48 8B 06 48 8B CE FF 10 48 8B C8 45 33 C9 4C 8B C7 48 8B D6 E8 ? ? ? ? EB"},
            {.name="CLIENT_SETTINGS_REF",       .field=&ResolvedAddresses::client_settings_ref,       .offset=0x00, .bytes="48 8D 15 ? ? ? ? 48 8B 0D ? ? ? ? E8 ? ? ? ? 48 89 05 ? ? ? ? 38 98 CA 00 00 00"},
            {.name="GAMETIME_SETTINGS_REF",     .field=&ResolvedAddresses::gametime_settings_ref,     .offset=0x00, .bytes="48 8D 15 ? ? ? ? 48 8B 0D ? ? ? ? E8 ? ? ? ? 48 89 05 ? ? ? ? B9 FF 7F 00 00"},
            {.name="RENDERDEVICE_SETTINGS_REF", .field=&ResolvedAddresses::renderdevice_settings_ref, .offset=0x00, .bytes="48 8B 0D ? ? ? ? 48 8D 15 ? ? ? ? E8 ? ? ? ? 48 89 05 ? ? ? ? 45 33 C0 48 8D 15"},
            {.name="MAIN_PAUSE_SCALE",          .field=&ResolvedAddresses::main_pause_scale,          .offset=0x00, .bytes="F2 44 0F 10 05 ? ? ? ? 44 38 76 22 74 ? 0F 57 C0 EB ? 41 0F 28 C0 48 8B 05 ? ? ? ?"},
            {.name="SOUND_PAUSE_EVENT",         .field=&ResolvedAddresses::sound_pause_event,         .offset=0x00, .bytes="40 57 48 83 EC 20 48 8B F9 48 8B 0D ? ? ? ?"},
            {.name="RVC_FRAME_INTERPOLATION",   .field=&ResolvedAddresses::rvc_frame_interpolation_update,  .offset=0x00, .bytes="40 53 48 83 EC 20 48 8B D9 48 8B 89 80 06 00 00 48 8B 01 FF 50 38"},
            {.name="SCREEN_EFFECT_POST_QUERY",  .field=&ResolvedAddresses::screen_effect_post_query_update, .offset=0x00, .bytes="48 89 5C 24 10 48 89 6C 24 18 48 89 74 24 20 41 56 48 81 EC D0 00 00 00"},
        });
        // clang-format on
    };
} // namespace games
