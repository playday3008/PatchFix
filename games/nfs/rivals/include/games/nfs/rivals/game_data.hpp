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

        /// Origin's DRM (`Core/Activation64.dll`, the executable's only import) decrypts `.text`
        /// and the data sections at runtime, before the original entry point runs.
        static constexpr bool origin_drm = true;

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
            /// In the game window's WndProc, `mov [rsp+lParam], r9` right after the prologue;
            /// hwnd in `rcx`, message in `edx`, wParam in `r8`, lParam in `r9`.
            std::optional<std::uintptr_t> base_wndproc;
            /// In the renderer's per-frame present, `mov rax, [rbx+10h]` before it reads the
            /// display settings to pick exclusive fullscreen or windowed; renderer in `rbx`.
            std::optional<std::uintptr_t> renderer_present;
            /// In the profile save of the display settings, `mov rbx, [rsp+30h]` right after
            /// `setnz r8b` turned `RenderDevice.Fullscreen` into the `FullscreenEnabled` value.
            std::optional<std::uintptr_t> profile_save_fullscreen;
            /// Entry of the renderer's setFullscreen(renderer, fullscreen), fullscreen in `dl`;
            /// the client's `ClientWantFullscreenMessage` handler and its Alt+Enter handling
            /// write `RenderDevice.Fullscreen` through it.
            std::optional<std::uintptr_t> renderer_set_fullscreen;
            /// `lea rdx, AntSettings TypeInfo`; `mov rcx, [SettingsManager]`; `call getByType`,
            /// followed by a read of `InterpolatePoses`.
            std::optional<std::uintptr_t> ant_settings_ref;
            /// In the frame timer's variable frame rate cap, `test al, al` on the result of the
            /// check that the window is neither minimized nor hidden; zero makes the timer cap at
            /// `GameTimeSettings.MaxInactiveVariableFps`.
            std::optional<std::uintptr_t> frame_limit_active;
            /// Entry of the engine's window focus test: its activation flag is set and the game
            /// window is the foreground window. The audio mute on focus loss uses it.
            std::optional<std::uintptr_t> window_focused;
            /// In the main update, the `movsd xmm8, 1.0` just before `cmp [rsi+22h], r14b` picks
            /// the simulation timer's scale from the paused flag, with the main object in `rsi`.
            std::optional<std::uintptr_t> main_pause_scale;
            /// In the server update, the `movaps xmm1, xmm6` where every path meets with the
            /// update's time in `xmm6` and `xmm7` and its tick count in `ebp`, all zero when the
            /// player is not ready; server in `rsi`.
            std::optional<std::uintptr_t> server_update_time;
            /// In `HavokPhysicsManager::update`, the `mov rax, [rsi+1C0h]` reading
            /// `PhysicsSettings` to check `Enable`; the branch taken while it is off starts 0x0D
            /// bytes later. Manager in `rsi`.
            std::optional<std::uintptr_t> physics_enable_check;
            /// Entry of the function that adds a listener to the client physics world's manager,
            /// which starts by loading the global holding that world (`mov rcx, [world]` at +3).
            std::optional<std::uintptr_t> client_physics_world_ref;
            /// Entry of the rumble manager's per-frame update, `update(manager, frameTime)`,
            /// which sends the strongest live request to the controller.
            std::optional<std::uintptr_t> rumble_update;
            /// Entry of the rumble manager's clear, `clear(manager)`, which drops every request
            /// and stops the motors; its `ret` is at +0xC2.
            std::optional<std::uintptr_t> rumble_clear;
            /// In the entity update dispatcher, `mov r8, [rbp+r8*8+10h]` just before an
            /// updater's update is called; updater in `rcx`, update info in `r13`, pass in `rsi`.
            std::optional<std::uintptr_t> entity_update_call;
            /// In the same dispatcher, `lea r8, [rbp+810h]` just before an updater's prepare is
            /// called; updater in `rcx`, pass in `rsi`. The call returns to +0x0D.
            std::optional<std::uintptr_t> entity_prepare_call;
            /// `mov rcx, [audioMixer]` before a call in the sound output setup.
            std::optional<std::uintptr_t> audio_mixer_ref;
            /// Entry of the mixer's `setMixGroupPause(mixer, group or null for the root, pause)`,
            /// which counts pauses per group and marks every group whose chain counts any.
            std::optional<std::uintptr_t> mix_group_pause;
            /// In the network clock's stopwatch update, `sub rdx, [rbx]` taking the time since the
            /// last read: `QueryPerformanceCounter` in `rax` and `rdx`, stopwatch in `rbx`.
            std::optional<std::uintptr_t> stopwatch_advance;
            /// In the client's network time getter, `mov rax, [clientContext]`; the stopwatch is
            /// `[[[context]+68h]+38h]+0A8h`.
            std::optional<std::uintptr_t> client_clock_ref;
            /// Entry of the server's network time getter, `mov rax, [server]`; the stopwatch is
            /// `[[server]+68h]+0A8h`.
            std::optional<std::uintptr_t> server_clock_ref;
            /// In the particle emitter manager's constructor, `mov [manager], rdi` storing it to
            /// its global.
            std::optional<std::uintptr_t> emitter_manager_ref;
            /// In the Ginsu player's render, `cmp byte [rcx+88h], 0` checking it has engine data;
            /// player in `rbx` and `rcx`, render context in `r13`. 0x0B bytes later is the
            /// epilogue (`add rsp, 0D8h; pop r13; pop rbx; ret`) of its early return.
            std::optional<std::uintptr_t> ginsu_render_active;
            /// Entry of `ClientAiDirectorEntity`'s per-frame update(updatable, info), which moves
            /// the proxies of distant AI drivers along their heading by the info's frame time.
            std::optional<std::uintptr_t> ai_director_update;
            /// Entry of `ClientRaceVehicleComponent::onPostPhysicsUpdateSync(component, info)`, run
            /// once per sim tick per race vehicle.
            std::optional<std::uintptr_t> rvc_post_physics_update;
            /// Entry of the `ClientRaceVehicleComponent` destructor.
            std::optional<std::uintptr_t> rvc_destructor;
            /// Entry of the client's per-tick update.
            std::optional<std::uintptr_t> client_tick;
            /// Entry of `ClientCameraViewManager::postFrameUpdate`, called once per frame after the
            /// frame's ticks with the client's interpolation factor in `xmm3`.
            std::optional<std::uintptr_t> camera_views_post_frame_update;
            /// In the client update, `movss xmm7, [rbp-31h]` loading this frame's interpolation
            /// factor, after the frame's ticks and before the frame-interpolation pass, the
            /// PostFrame update pass and the camera update.
            std::optional<std::uintptr_t> client_frame_factor;
            /// In the client update, `mov [rsp+20h], rsi` setting up the call that runs this
            /// frame's ticks; reached once per frame on every path, before the ticks and the
            /// frame-interpolation pass.
            std::optional<std::uintptr_t> client_frame_start;
            /// In `ClientRaceVehicleComponent::onFrameInterpolationUpdate`, the
            /// `test byte [rbx+28h], 10h` right after the call that resets the entity root to the
            /// raw physics pose, with the component in `rbx`.
            std::optional<std::uintptr_t> rvc_after_root_reset;
            /// In the HUD sway update (`ClientUIScreenEffectEntity` updater), right after the call
            /// that returns a pointer to the vehicle's linear velocity in `rax`, vehicle entity in
            /// `rdi`.
            std::optional<std::uintptr_t> hud_sway_velocity;
            /// In the same update, right after `movaps xmm3, [rdi+2350h]` loads the vehicle's
            /// acceleration.
            std::optional<std::uintptr_t> hud_sway_acceleration;
            /// In the `ClientRaceLightComponent` constructor, `lea rax, [vtable]` before it is
            /// stored to the object.
            std::optional<std::uintptr_t> light_component_vtable_ref;
            /// In the active aero component's constructor, `lea rax, [vtable]` before it is stored
            /// to the object.
            std::optional<std::uintptr_t> aero_component_vtable_ref;
            /// In the active aero update, the `call` of `ProxyPropertyWriter<float>::operator=(
            /// writer, const float *)` publishing its third value.
            std::optional<std::uintptr_t> float_property_assign_call;
            /// Entry of the `ClientFxComponent` update of one effect group, `update(group,
            /// culled)`, which places the group's emitters from the component's copy of the
            /// vehicle's root.
            std::optional<std::uintptr_t> fx_group_update;
            /// In the `ClientFxComponent` wheel effect update, `lea rdx, [rdi+50h]` once a wheel's
            /// effects were placed from the transform at `[rbp-50h]`; wheel state in `rdi`,
            /// component at `[rsp+60h]`.
            std::optional<std::uintptr_t> fx_wheel_placed;
            /// In the same update, `mov rcx, [effectManager]` followed by the call of
            /// `setEffectTransform(manager, handle, transform)`.
            std::optional<std::uintptr_t> effect_set_transform_ref;
            /// In the `CinebotCamera` constructor, `lea rax, [vtable]` before it is stored to the
            /// object.
            std::optional<std::uintptr_t> cinebot_vtable_ref;
            /// Body of the `CinebotCamera` destructor, camera in `rcx`.
            std::optional<std::uintptr_t> cinebot_destructor;
            /// Entry of `CinebotCamera::postFrameUpdate(camera, info)`.
            std::optional<std::uintptr_t> cinebot_post_frame;
            /// In the same function, `mov rdx, [rbx+580h]` where both paths of its clamp of the
            /// time step to 0.033 meet, with the step at `[rsp+38h]` and the clamped step at
            /// `[rsp+3Ch]`; camera in `rbx`.
            std::optional<std::uintptr_t> cinebot_step_clamped;
            /// Entry of the Cinebot lookup from a mode handle to its mode entity, or null.
            std::optional<std::uintptr_t> cinebot_find_mode;
            /// At the end of the client tick, `jmp` to the camera views' post-sim update.
            std::optional<std::uintptr_t> camera_views_post_sim_jump;
            /// In the loose-part hinge update, where the wobble amplitude (xmm10) is known; the
            /// update's frame time is in xmm6.
            std::optional<std::uintptr_t> loose_part_wobble_amplitude;
            /// In the Ginsu player's render, `movss [rbx+220h], xmm0` storing a changed target
            /// frequency, right after the slew restarted; player in `rbx`, slew length in `xmm3`.
            std::optional<std::uintptr_t> ginsu_slew_restart;
            /// In the audio listener's per-frame update, `movdqa xmm1, [rbx+110h]` loading the
            /// listener offset the sim ticks added up, before it is applied in the camera's axes
            /// and cleared; audio object in `rbx`. Updates without a listener or with a zero frame
            /// time skip both, so the offset keeps adding up until an update gets here.
            std::optional<std::uintptr_t> listener_offset_apply;
            /// `mov [global], rbx` storing the object whose `+60h` points to the sim tick counter.
            std::optional<std::uintptr_t> sim_tick_ref;
            /// Entry of the client's per-frame update.
            std::optional<std::uintptr_t> client_update;
            /// In the rigid mesh renderer's primitive build, the two `addss xmm2, [rsi+8Ch]` that
            /// add the wind step to a mesh's animation phase.
            std::optional<std::uintptr_t> wind_rigid_step;
            std::optional<std::uintptr_t> wind_rigid_step_2;
            /// The same in the static mesh renderer: `addss xmm5, [rsi+134h]` and
            /// `addss xmm2, [rsi+134h]`.
            std::optional<std::uintptr_t> wind_static_step;
            std::optional<std::uintptr_t> wind_static_step_2;
            /// In `WheelNFS::getFrameInterpolationState(wheel, out, previous, latest, factor)`,
            /// the `movsxd rax, [rcx+22Ch]` after the spin quaternion is loaded into `xmm9` and the
            /// factor into `xmm11`; states in `r8` and `r9`.
            std::optional<std::uintptr_t> wheel_interpolation_spin;
            /// In the map widget update, `movaps xmm0, xmm7` before the cursor velocity is scaled
            /// by `xmm7 = 1 - FrictionalForce`; frame time in `xmm10`, widget data in `rsi`.
            std::optional<std::uintptr_t> map_cursor_decay;
            /// `mulps xmm2, xmm0` scaling the cursor's input velocity by the widget's gain.
            std::optional<std::uintptr_t> map_cursor_impulse;
            /// `mulps xmm1, xmm0` multiplying velocity * frame time by the frame time again.
            std::optional<std::uintptr_t> map_cursor_move;
            /// In the map zoom update, `mulss xmm2, [rcx+4F4h]` scaling the frame time by the zoom
            /// rate; frame time in `xmm1` and `xmm2`.
            std::optional<std::uintptr_t> map_zoom_step;
            /// In the UI movie slot update, `mov rcx, [rdi+8]` reading the slot's player after the
            /// slot's critical section is released; slot in `rdi`.
            std::optional<std::uintptr_t> movie_poll_player;
            /// The UI movie slot update's exit (`mov rbx, [rsp+48h]`), which every path reaches.
            std::optional<std::uintptr_t> movie_poll_exit;
            /// Entry of the UI movie slot stop, slot in `rcx`.
            std::optional<std::uintptr_t> movie_stop;
            /// Entry of the movie player's destructor body (`close()`, then deleting its critical
            /// section), player in `rcx`.
            std::optional<std::uintptr_t> movie_player_free;
            /// Entry of the `renderDispatch` render job, which reads the global holding the
            /// renderer and takes its device lock (`DxThreadOwnershipCs`).
            std::optional<std::uintptr_t> render_dispatch;
            /// In the NavPower area tree rebuild, `mov rax, [r14+20h]` loading the object of the
            /// area entry in `r14` (tree in `rdi`, slot index in `ebx`) just before reading it.
            std::optional<std::uintptr_t> area_entry_load;
            /// In the navmesh manager's unregister, `lea rdx, [rbx+10h]` before the found entry
            /// (in `rbx`) is queued for removal.
            std::optional<std::uintptr_t> navmesh_unregister_queue;
            /// `bfx::RemoveResource(handle)` on the default space.
            std::optional<std::uintptr_t> navpower_remove_resource;
            /// In `DelayEntity`'s teardown, `mov rax, [rbx+28h]` after the base class's teardown,
            /// entity in `rbx`, before it tail-calls its cancel.
            std::optional<std::uintptr_t> delay_entity_teardown;
            /// In `DelayEntity`'s cancel, `cmp byte [rcx+30h], 0` testing its pending count; 0x47
            /// on is `lea rcx, [updaters]` and 0x61 on the `call` of the updater's remover.
            std::optional<std::uintptr_t> delay_entity_cancel;
            /// `Entity::setTransform(entity, transform, notifyPhysics)`.
            std::optional<std::uintptr_t> entity_set_transform;
            /// `ProxyPropertyWriter<LinearTransform>::operator=(writer, value)`.
            std::optional<std::uintptr_t> transform_property_assign;
            /// Entry of the message manager's immediate dispatch, message in `rdx`.
            std::optional<std::uintptr_t> message_dispatch;
            /// In the menu root widget's deinit, `test rcx, rcx` a few instructions before
            /// `mov [menuRoot], 0`, which clears the global holding the live
            /// `ClientUIMenuRootWidgetEntity`.
            std::optional<std::uintptr_t> menu_root_clear;
            /// Entry of the NFS UI widget's setShown(widget, shown), shown in `dl`.
            std::optional<std::uintptr_t> widget_set_shown;
            /// Entry of the menu root's selectTab(root, submenu, ...), submenu in `rdx`.
            std::optional<std::uintptr_t> menu_select_tab;
        };

        // clang-format off
        static constexpr auto scan_entries = std::to_array<ScanEntry<ResolvedAddresses>>({
            {.name="SETTINGS_APPLY_TYPED",      .field=&ResolvedAddresses::settings_apply_typed,           .offset=0x15,  .bytes="48 8B 72 08 48 8B 7C 24 60 48 83 E7 FC 48 8B 06 48 8B CE FF 10 48 8B C8 45 33 C9 4C 8B C7 48 8B D6 E8 ? ? ? ? EB"},
            {.name="CLIENT_SETTINGS_REF",       .field=&ResolvedAddresses::client_settings_ref,            .offset=0x00,  .bytes="48 8D 15 ? ? ? ? 48 8B 0D ? ? ? ? E8 ? ? ? ? 48 89 05 ? ? ? ? 38 98 CA 00 00 00"},
            {.name="GAMETIME_SETTINGS_REF",     .field=&ResolvedAddresses::gametime_settings_ref,          .offset=0x00,  .bytes="48 8D 15 ? ? ? ? 48 8B 0D ? ? ? ? E8 ? ? ? ? 48 89 05 ? ? ? ? B9 FF 7F 00 00"},
            {.name="ANT_SETTINGS_REF",          .field=&ResolvedAddresses::ant_settings_ref,               .offset=0x00,  .bytes="48 8D 15 ? ? ? ? 48 8B 0D ? ? ? ? E8 ? ? ? ? 48 89 05 ? ? ? ? 80 78 47 00 B8 01 00 00 00"},
            {.name="RENDERDEVICE_SETTINGS_REF", .field=&ResolvedAddresses::renderdevice_settings_ref,      .offset=0x00,  .bytes="48 8B 0D ? ? ? ? 48 8D 15 ? ? ? ? E8 ? ? ? ? 48 89 05 ? ? ? ? 45 33 C0 48 8D 15"},
            {.name="FRAME_LIMIT_ACTIVE",        .field=&ResolvedAddresses::frame_limit_active,             .offset=0x20,  .bytes="F3 0F 10 75 34 0F 28 C6 F3 41 0F 5C C6 41 0F 2F C1 73 08 F3 0F 10 35 ? ? ? ? E8 ? ? ? ? 84 C0 75 0E F3 0F 10 45 38"},
            {.name="WINDOW_FOCUSED",            .field=&ResolvedAddresses::window_focused,                 .offset=0x00,  .bytes="48 83 EC 28 48 83 3D ? ? ? ? 00 0F B6 05 ? ? ? ? 74 13 84 C0 74 2C FF 15"},
            {.name="BASE_WNDPROC",              .field=&ResolvedAddresses::base_wndproc,                   .offset=0x00,  .bytes="4C 89 4C 24 58 4D 8B F0 44 8B EA 4C 8B F9 81 FA 0D 03 00 00"},
            {.name="RENDERER_PRESENT",          .field=&ResolvedAddresses::renderer_present,               .offset=0x0C,  .bytes="44 0F B6 EA 48 8B D9 E8 ? ? ? ? 48 8B 43 10 48 89 43 20 48 8B 8B F0 00 00 00"},
            {.name="PROFILE_SAVE_FULLSCREEN",   .field=&ResolvedAddresses::profile_save_fullscreen,        .offset=0x08,  .bytes="44 38 40 71 41 0F 95 C0 48 8B 5C 24 30 48 83 C4 20 5F E9"},
            {.name="RENDERER_SET_FULLSCREEN",   .field=&ResolvedAddresses::renderer_set_fullscreen,        .offset=0x00,  .bytes="48 8B 41 78 88 50 71 C3"},
            {.name="MAIN_PAUSE_SCALE",          .field=&ResolvedAddresses::main_pause_scale,               .offset=0x00,  .bytes="F2 44 0F 10 05 ? ? ? ? 44 38 76 22 74 ? 0F 57 C0 EB ? 41 0F 28 C0 48 8B 05 ? ? ? ?"},
            {.name="SERVER_UPDATE_TIME",        .field=&ResolvedAddresses::server_update_time,             .offset=0x0C,  .bytes="84 C0 75 08 0F 57 F6 0F 28 FE 8B EB 0F 28 CE 48 8B 8E C0 00 00 00"},
            {.name="PHYSICS_ENABLE_CHECK",      .field=&ResolvedAddresses::physics_enable_check,           .offset=0x00,  .bytes="48 8B 86 C0 01 00 00 80 78 3C 00 75 ? 48 8B 8E 70 02 00 00 E8"},
            {.name="CLIENT_PHYSICS_WORLD_REF",  .field=&ResolvedAddresses::client_physics_world_ref,       .offset=0x00,  .bytes="48 8B D1 48 8B 0D ? ? ? ? 48 85 C9 74 ? 48 8B 49 50 48 8B 52 28 48 8B 01 48 FF 60 20"},
            {.name="RUMBLE_UPDATE",             .field=&ResolvedAddresses::rumble_update,                  .offset=0x00,  .bytes="48 89 74 24 10 48 89 7C 24 18 41 56 48 83 EC 50 0F 29 74 24 40 48 8B F9 0F 28 F1 E8"},
            {.name="RUMBLE_CLEAR",              .field=&ResolvedAddresses::rumble_clear,                   .offset=-0x20, .bytes="48 8B D7 48 8B 3F 48 8D 4B 18 41 B8 20 00 00 00 E8 ? ? ? ? 48 3B FB 75 E6 48 8B 74 24 30 48 89 1B 48 89 5B 08 33 C0 89 43 10 48 89 43 20 48 89 43 28 C7 43 30 00 00 80 3F C6 43 34 01"},
            {.name="ENTITY_UPDATE_CALL",        .field=&ResolvedAddresses::entity_update_call,             .offset=0x19,  .bytes="48 8B 4B 08 48 63 86 EC 00 00 00 49 89 8C C7 ? ? ? ? 48 8B 01 44 8B C7 4E 8B 44 C5 10 49 8B D5 FF 50 10"},
            {.name="ENTITY_PREPARE_CALL",       .field=&ResolvedAddresses::entity_prepare_call,            .offset=0x07,  .bytes="49 8B 4E 08 48 8B 01 4C 8D 85 10 08 00 00 49 8B D7 FF 50 08"},
            {.name="MIX_GROUP_PAUSE",           .field=&ResolvedAddresses::mix_group_pause,                .offset=-0x0A, .bytes="4C 8B D9 48 85 D2 74 06 0F B7 4A 20 EB 02 33 C9 41 0F AF 8B F8 16 00 00 49 03 8B F0 16 00 00 45 84 C0"},
            {.name="AUDIO_MIXER_REF",           .field=&ResolvedAddresses::audio_mixer_ref,                .offset=0x0F,  .bytes="48 8B 53 68 48 85 D2 74 28 F6 47 7C 08 75 14 48 8B 0D ? ? ? ? E8"},
            {.name="STOPWATCH_ADVANCE",         .field=&ResolvedAddresses::stopwatch_advance,              .offset=0x11,  .bytes="48 8B D9 E8 ? ? ? ? 0F 57 C0 0F 57 C9 48 8B D0 48 2B 13 48 89 03 48 01 53 08 F2 48 0F 2A C2"},
            {.name="CLIENT_CLOCK_REF",          .field=&ResolvedAddresses::client_clock_ref,               .offset=0x00,  .bytes="48 8B 05 ? ? ? ? 48 8B 48 68 E8 ? ? ? ? 48 8D 48 08 48 83 C4 28 E9"},
            {.name="SERVER_CLOCK_REF",          .field=&ResolvedAddresses::server_clock_ref,               .offset=0x00,  .bytes="48 8B 05 ? ? ? ? 48 8B 48 68 48 83 C1 08 E9"},
            {.name="EMITTER_MANAGER_REF",       .field=&ResolvedAddresses::emitter_manager_ref,            .offset=0x21,  .bytes="66 C7 87 10 3A 00 00 00 01 C6 87 12 3A 00 00 00 89 AF 14 3A 00 00 48 C7 87 18 3A 00 00 00 00 80 3F 48 89 3D"},
            {.name="GINSU_RENDER_ACTIVE",       .field=&ResolvedAddresses::ginsu_render_active,            .offset=0x10,  .bytes="0F B6 41 52 4C 8B EA 48 8B D9 88 82 C0 C4 00 00 80 B9 88 00 00 00 00 75 0D 33 C0 48 81 C4 D8 00 00 00 41 5D 5B C3"},
            {.name="AI_DIRECTOR_UPDATE",        .field=&ResolvedAddresses::ai_director_update,             .offset=0x00,  .bytes="48 8B C4 55 41 54 41 55 41 56 41 57 48 8D A8 D8 FD FF FF 48 81 EC 00 03 00 00 48 C7 45 38 FE FF FF FF 48 89 58 10 48 89 70 18 48 89 78 20 0F 29 70 C8 0F 29 78 B8 44 0F 29 40 A8 44 0F 29 48 98 44 0F 29 50 88 44 0F 29 98 78 FF FF FF 44 0F 29 A0 68 FF FF FF"},
            {.name="RVC_POST_PHYSICS_UPDATE",   .field=&ResolvedAddresses::rvc_post_physics_update,        .offset=0x00,  .bytes="40 55 53 41 54 48 8D 6C 24 B0 48 81 EC 50 01 00 00"},
            {.name="RVC_DESTRUCTOR",            .field=&ResolvedAddresses::rvc_destructor,                 .offset=-0x24, .bytes="48 8D 05 ? ? ? ? 48 89 01 48 8D 05 ? ? ? ? 48 89 41 70 48 8D 05 ? ? ? ? 48 89 81 10"},
            {.name="CLIENT_TICK",               .field=&ResolvedAddresses::client_tick,                    .offset=0x00,  .bytes="48 89 74 24 10 57 48 83 EC 30 F3 0F 10 0A 41 B0 01"},
            {.name="CAMERA_VIEWS_POST_FRAME",   .field=&ResolvedAddresses::camera_views_post_frame_update, .offset=0x00,  .bytes="48 89 5C 24 10 57 48 83 EC 60 0F 29 74 24 50 0F 29 7C 24 40 33 DB 48 8B F9"},
            {.name="ENTITY_SET_TRANSFORM",      .field=&ResolvedAddresses::entity_set_transform,           .offset=0x00,  .bytes="48 89 5C 24 08 57 48 83 EC 60 4C 8B 59 38 48 8B DA"},
            {.name="HUD_SWAY_VELOCITY",         .field=&ResolvedAddresses::hud_sway_velocity,              .offset=0x00,  .bytes="44 0F 28 4C 24 20 44 0F 28 05 ? ? ? ? 48 8B 4B 40"},
            {.name="HUD_SWAY_ACCELERATION",     .field=&ResolvedAddresses::hud_sway_acceleration,          .offset=0x07,  .bytes="0F 28 9F 50 23 00 00 48 8B 4B 48 41 0F 28 D0 41 0F 28 C9"},
            {.name="CLIENT_FRAME_FACTOR",       .field=&ResolvedAddresses::client_frame_factor,            .offset=0x0F,  .bytes="F3 41 0F 10 46 10 E8 ? ? ? ? 48 8B 4B 78 F3 0F 10 7D CF 48 85 C9 0F 84"},
            {.name="CLIENT_FRAME_START",        .field=&ResolvedAddresses::client_frame_start,             .offset=0x00,  .bytes="48 89 74 24 20 45 0F B6 CC 4D 8B C6 48 8D 55 CF 48 8B CB E8"},
            {.name="FX_GROUP_UPDATE",           .field=&ResolvedAddresses::fx_group_update,                .offset=0x00,  .bytes="40 55 41 54 41 55 41 56 41 57 48 8D AC 24 00 E7 FF FF B8 00 1A 00 00 E8 ? ? ? ? 48 2B E0 48 C7 45 88 FE FF FF FF"},
            {.name="FX_WHEEL_PLACED",           .field=&ResolvedAddresses::fx_wheel_placed,                .offset=0x00,  .bytes="48 8D 57 50 48 8D 4D 04 E8 ? ? ? ? 48 8B 5D A0 48 8B 0B 48 81 C1 6C 03 00 00"},
            {.name="EFFECT_SET_TRANSFORM_REF",  .field=&ResolvedAddresses::effect_set_transform_ref,       .offset=0x17,  .bytes="89 77 0C 48 8D 5F 30 BE 04 00 00 00 0F 1F 44 00 00 4C 8D 45 B0 8B 13 48 8B 0D ? ? ? ? E8"},
            {.name="LIGHT_COMPONENT_VTABLE",    .field=&ResolvedAddresses::light_component_vtable_ref,     .offset=0x00,  .bytes="48 8D 05 ? ? ? ? 49 89 45 00 49 8D 95 90 01 00 00 48 89 4A 08"},
            {.name="AERO_COMPONENT_VTABLE",     .field=&ResolvedAddresses::aero_component_vtable_ref,      .offset=0x00,  .bytes="48 8D 05 ? ? ? ? 48 89 01 48 8D 91 88 01 00 00"},
            {.name="FLOAT_PROPERTY_ASSIGN_CALL",.field=&ResolvedAddresses::float_property_assign_call,     .offset=0x0F,  .bytes="48 8D 8D D8 01 00 00 F3 0F 11 85 E4 02 00 00 E8"},
            {.name="CINEBOT_VTABLE_REF",        .field=&ResolvedAddresses::cinebot_vtable_ref,             .offset=0x0C,  .bytes="48 8B DA 48 8B F9 E8 ? ? ? ? 90 48 8D 05 ? ? ? ? 48 89 07 33 C0 88 84 24 C8 00 00 00"},
            {.name="CINEBOT_DESTRUCTOR",        .field=&ResolvedAddresses::cinebot_destructor,             .offset=0x00,  .bytes="48 89 4C 24 08 57 48 83 EC 30 48 C7 44 24 20 FE FF FF FF 48 89 5C 24 48 48 8B D9 48 8D 05 ? ? ? ? 48 89 01 E8 ? ? ? ? 48 8B 8B 70 05 00 00"},
            {.name="CINEBOT_FIND_MODE",         .field=&ResolvedAddresses::cinebot_find_mode,              .offset=0x00,  .bytes="48 83 EC 18 4C 8B 01 8B 41 08 33 D2 45 8B 48 10 4D 8B 50 08 41 F7 F1 49 8B 04 D2"},
            {.name="CINEBOT_POST_FRAME",        .field=&ResolvedAddresses::cinebot_post_frame,             .offset=0x00,  .bytes="48 89 5C 24 08 57 48 83 EC 20 48 8B FA 48 8B D9 E8 ? ? ? ? 80 7F 10 00 75 ? 48 83 BB 78 05 00 00 00"},
            {.name="CINEBOT_STEP_CLAMPED",      .field=&ResolvedAddresses::cinebot_step_clamped,           .offset=0x27,  .bytes="F3 0F 10 0F F3 0F 10 05 ? ? ? ? 0F 2F C1 F3 0F 11 4C 24 38 76 08 F3 0F 11 4C 24 3C EB 08 C7 44 24 3C 02 2B 07 3D 48 8B 93 80 05 00 00"},
            {.name="CAMERA_VIEWS_POST_SIM_JUMP",.field=&ResolvedAddresses::camera_views_post_sim_jump,     .offset=0x16,  .bytes="F3 0F 10 57 0C F3 0F 10 0F 45 33 C9 48 8B 74 24 48 48 83 C4 30 5F E9"},
            {.name="GINSU_SLEW_RESTART",        .field=&ResolvedAddresses::ginsu_slew_restart,             .offset=0x1B,  .bytes="0F 2E 83 20 02 00 00 F3 0F 59 D9 74 1C 8B 83 24 02 00 00 F3 0F 11 9B 18 02 00 00 F3 0F 11 83 20 02 00 00 89 83 1C 02 00 00"},
            {.name="LISTENER_OFFSET_APPLY",     .field=&ResolvedAddresses::listener_offset_apply,          .offset=0x07,  .bytes="0F 29 A3 00 01 00 00 66 0F 6F 8B 10 01 00 00 66 0F 70 C1 00"},
            {.name="SIM_TICK_REF",              .field=&ResolvedAddresses::sim_tick_ref,                   .offset=0x12,  .bytes="48 8B 4B 28 48 83 C1 08 BA 7C 0E 3A A2 E8 ? ? ? ? 48 89 1D"},
            {.name="CLIENT_UPDATE",             .field=&ResolvedAddresses::client_update,                  .offset=0x00,  .bytes="48 8B C4 55 56 57 41 54 41 55 41 56 41 57 48 8D 68 A1 48 81 EC C0 00 00 00 48 C7 45 C7 FE FF FF FF"},
            {.name="WIND_RIGID_STEP",           .field=&ResolvedAddresses::wind_rigid_step,                .offset=0x49,  .bytes="0F 28 4C 24 40 F3 0F 10 58 10 0F 59 C9 F3 41 0F 59 DE 66 0F 70 C1 00 66 0F 70 D1 55 66 0F 70 C9 AA 0F 58 D0 F3 41 0F 58 DC 0F 57 C0 F3 41 0F 59 DF 0F 58 D1 F3 0F 51 C2 F3 41 0F 59 C5 F3 0F 58 C3 0F 28 D0 F3 41 0F 58 C4 F3 0F 58 96 8C 00 00 00"},
            {.name="WIND_RIGID_STEP_2",         .field=&ResolvedAddresses::wind_rigid_step_2,              .offset=0x49,  .bytes="0F 28 4C 24 30 F3 0F 10 58 10 0F 59 C9 F3 41 0F 59 DE 66 0F 70 C1 00 66 0F 70 D1 55 66 0F 70 C9 AA 0F 58 D0 F3 41 0F 58 DC 0F 57 C0 F3 41 0F 59 DF 0F 58 D1 F3 0F 51 C2 F3 41 0F 59 C5 F3 0F 58 C3 0F 28 D0 F3 41 0F 58 C4 F3 0F 58 96 8C 00 00 00"},
            {.name="WIND_STATIC_STEP",          .field=&ResolvedAddresses::wind_static_step,               .offset=0x1E,  .bytes="F3 0F 51 CA F3 41 0F 59 CE F3 41 0F 59 DF F3 41 0F 58 DC F3 0F 59 DE F3 0F 58 CB 0F 28 E9 F3 0F 58 AE 34 01 00 00"},
            {.name="WIND_STATIC_STEP_2",        .field=&ResolvedAddresses::wind_static_step_2,             .offset=0x1E,  .bytes="F3 0F 51 CA F3 41 0F 59 CE F3 41 0F 59 DF F3 41 0F 58 DC F3 0F 59 DE F3 0F 58 CB 0F 28 D1 F3 0F 58 96 34 01 00 00"},
            {.name="WHEEL_INTERP_SPIN",         .field=&ResolvedAddresses::wheel_interpolation_spin,       .offset=0x13,  .bytes="F3 44 0F 10 9C 24 F0 00 00 00 F3 44 0F 10 25 ? ? ? ? 48 63 81 2C 02 00 00 45 0F 57 ED"},
            {.name="MAP_CURSOR_DECAY",          .field=&ResolvedAddresses::map_cursor_decay,               .offset=0x08,  .bytes="F3 0F 5C BE 08 01 00 00 0F 28 C7 0F C6 C0 00 0F 59 83 00 02 00 00 0F 29 83 00 02 00 00"},
            {.name="MAP_CURSOR_IMPULSE",        .field=&ResolvedAddresses::map_cursor_impulse,             .offset=0x07,  .bytes="0F 14 D1 0F C6 C0 00 0F 59 D0 0F 58 93 00 02 00 00 0F 29 93 00 02 00 00"},
            {.name="MAP_CURSOR_MOVE",           .field=&ResolvedAddresses::map_cursor_move,                .offset=0x07,  .bytes="0F 59 8B 00 02 00 00 0F 59 C8 0F 58 8B D0 01 00 00 0F 29 8B D0 01 00 00"},
            {.name="MAP_ZOOM_STEP",             .field=&ResolvedAddresses::map_zoom_step,                  .offset=0x03,  .bytes="0F 28 D1 F3 0F 59 91 F4 04 00 00 F3 0F 59 D1"},
            {.name="LOOSE_PART_WOBBLE_AMP",     .field=&ResolvedAddresses::loose_part_wobble_amplitude,    .offset=0x00,  .bytes="48 8B 57 60 44 8B 4A FC 41 83 F9 02 73 ? 45 85"},
            {.name="AREA_ENTRY_LOAD",           .field=&ResolvedAddresses::area_entry_load,                .offset=0x00,  .bytes="49 8B 46 20 F3 0F 10 50 14 F3 41 0F 59 D0"},
            {.name="NAVMESH_UNREGISTER_QUEUE",  .field=&ResolvedAddresses::navmesh_unregister_queue,       .offset=0x05,  .bytes="48 3B DF 74 47 48 8D 53 10 48 83 C1 48 E8"},
            {.name="NAVPOWER_REMOVE_RESOURCE",  .field=&ResolvedAddresses::navpower_remove_resource,       .offset=0x00,  .bytes="40 53 48 83 EC 20 48 8B D9 48 8B 0D ? ? ? ? E8 ? ? ? ? 84 C0 74 0C 48 8D 0D ? ? ? ? E8 ? ? ? ? 48 8B 0D ? ? ? ? E8 ? ? ? ? 48 8B D3 48 8B C8 48 83 C4 20 5B E9"},
            {.name="DELAY_ENTITY_TEARDOWN",     .field=&ResolvedAddresses::delay_entity_teardown,          .offset=0x00,  .bytes="48 8B 43 28 80 78 22 00 48 8B CB 0F 94 C2 48 83 C4 20 5B E9"},
            {.name="DELAY_ENTITY_CANCEL",       .field=&ResolvedAddresses::delay_entity_cancel,            .offset=0x00,  .bytes="80 79 30 00 0F B6 FA 48 8B D9 74 ? 48 8B 49 20 48 8D 54 24 30 E8 ? ? ? ? 48 8B 4B 28 4C 8D 44 24 30 48 8D 54 24 20 E8 ? ? ? ? 48 8D 15 ? ? ? ? 48 8B C8 E8 ? ? ? ? 0F 57 C0 0F 2F 00 73 ? 8B 43 18 48 8D 0D ? ? ? ? 83 E0 01 48 8B 0C C1 48 85 C9 74 ? 44 0F B6 C7 48 8B D3 E8"},
            {.name="MOVIE_POLL_PLAYER",         .field=&ResolvedAddresses::movie_poll_player,              .offset=0x00,  .bytes="48 8B 4F 08 48 85 C9 74 40 E8 ? ? ? ? 84 C0 75 37 48 8B 4F 08 E8"},
            {.name="MOVIE_POLL_EXIT",           .field=&ResolvedAddresses::movie_poll_exit,                .offset=0x04,  .bytes="C6 47 11 00 48 8B 5C 24 48 48 83 C4 30 5F C3"},
            {.name="MOVIE_STOP",                .field=&ResolvedAddresses::movie_stop,                     .offset=0x00,  .bytes="48 8B C4 48 89 48 08 57 48 81 EC 80 00 00 00 48 C7 40 D8 FE FF FF FF 48 89 58 10 0F 29 70 E8 48 8B D9 84 D2 74 07 C6 81 98 00 00 00 00 B8 01 00 00 00 F0 0F C1 01"},
            {.name="MOVIE_PLAYER_FREE",         .field=&ResolvedAddresses::movie_player_free,              .offset=0x00,  .bytes="48 89 4C 24 08 53 48 83 EC 30 48 C7 44 24 20 FE FF FF FF 48 8B D9 E8 ? ? ? ? 90 48 8D 4B 10 48 83 C4 30 5B E9"},
            {.name="RENDER_DISPATCH",           .field=&ResolvedAddresses::render_dispatch,                .offset=0x00,  .bytes="40 53 48 83 EC 20 48 8B 0D ? ? ? ? 48 8B 1D ? ? ? ? 48 8B 01 FF 50 30 48 8B CB E8 ? ? ? ? 48 8B 0D ? ? ? ? 48 8B 01 48 83 C4 20 5B 48 FF 60 38"},
            {.name="RVC_AFTER_ROOT_RESET",      .field=&ResolvedAddresses::rvc_after_root_reset,           .offset=0x1E,  .bytes="40 53 48 83 EC 20 48 8B D9 48 8B 89 80 06 00 00 48 8B 01 FF 50 38 48 8B CB E8 ? ? ? ? F6 43 28 10"},
            {.name="TRANSFORM_PROPERTY_ASSIGN", .field=&ResolvedAddresses::transform_property_assign,      .offset=0x00,  .bytes="48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 20 0F 28 02 48 8B F1 48 8B FA 0F 29 41"},
            {.name="MESSAGE_DISPATCH",          .field=&ResolvedAddresses::message_dispatch,               .offset=-0x06, .bytes="48 83 EC 40 48 C7 44 24 20 FE FF FF FF 48 89 5C 24 68 48 89 6C 24 70 48 89 74 24 78 4C 8B F2 48"},
            {.name="MENU_ROOT_CLEAR",           .field=&ResolvedAddresses::menu_root_clear,                .offset=0x00,  .bytes="48 85 C9 74 05 E8 ? ? ? ? 48 8B D7 48 8B CB 48 C7 05 ? ? ? ? 00 00 00 00 48 8B 5C 24 30"},
            {.name="WIDGET_SET_SHOWN",          .field=&ResolvedAddresses::widget_set_shown,               .offset=0x00,  .bytes="48 89 5C 24 08 57 48 83 EC 20 0F B6 FA 48 8B D9 38 91 28 01 00 00 74 2D E8 ? ? ? ? 4C 8B 43"},
            {.name="MENU_SELECT_TAB",           .field=&ResolvedAddresses::menu_select_tab,                .offset=0x00,  .bytes="48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 20 48 8B D9 48 8B 89 C8 01 00 00 41 8B"},
        });
        // clang-format on

        /// The first bytes of the functions behind the signatures that resolve through a negative
        /// offset, as on v1.4.0.0 (`NFS14_dump.exe`: RUMBLE_CLEAR 0x14033F240, MIX_GROUP_PAUSE
        /// 0x141080C70, RVC_DESTRUCTOR 0x14081A3A0, MESSAGE_DISPATCH 0x140117E50). Checked at
        /// install: a mismatch means the offset did not land on the function.
        static constexpr std::string_view rumble_clear_entry = "\x48\x89\x5C\x24\x10\x57\x48\x83";
        static constexpr std::string_view mix_group_pause_entry =
            "\x48\x89\x5C\x24\x08\x48\x89\x7C";
        static constexpr std::string_view rvc_destructor_entry = "\x48\x89\x4C\x24\x08\x57\x41\x56";
        static constexpr std::string_view message_dispatch_entry =
            "\x40\x57\x41\x56\x41\x57\x48\x83";
    };
} // namespace games
