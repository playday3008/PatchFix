// Layout offsets that signatures embed, checked against the generated structs, so a regenerated
// header that moves a field fails the build instead of a signature silently going stale.

#include <cstddef>

#include <tuple>

#include <Windows.h>

#include "core/patterns/encodes.hpp"

#include "games/game_data.hpp"

#include "games/nfs/rivals/game_data.hpp"
#include "games/nfs/rivals/hooks/delayed_events.hpp"
#include "games/nfs/rivals/structs.hpp"

namespace games::nfs::rivals {
    namespace {
        using Data = game_data<Rivals>;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Winvalid-offsetof"

        // Settings

        // cmp [rax+0CAh], bl
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "CLIENT_SETTINGS_REF"),
                                        28,
                                        offsetof(fb::ClientSettings, VisualFrameInterpolation),
                                        4));
        // cmp byte ptr [rax+47h], 0
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "ANT_SETTINGS_REF"),
                                        28,
                                        offsetof(fb::AntSettings, InterpolatePoses),
                                        1));
        // movss xmm6, [rbp+34h]; ...; movss xmm0, [rbp+38h], GameTimeSettings in rbp
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "FRAME_LIMIT_ACTIVE"),
                                        4,
                                        offsetof(fb::GameTimeSettings, MaxVariableFps),
                                        1));
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "FRAME_LIMIT_ACTIVE"),
                                        40,
                                        offsetof(fb::GameTimeSettings, MaxInactiveVariableFps),
                                        1));

        // Display

        // mov rax, [rcx+78h]; mov [rax+71h], dl
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "RENDERER_SET_FULLSCREEN"),
                                        3,
                                        offsetof(fb::Renderer, DisplaySettings),
                                        1));
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "RENDERER_SET_FULLSCREEN"),
                                        6,
                                        offsetof(fb::DxDisplaySettings, Fullscreen),
                                        1));
        // cmp [rax+71h], r8b
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "PROFILE_SAVE_FULLSCREEN"),
                                        3,
                                        offsetof(fb::DxDisplaySettings, Fullscreen),
                                        1));

        // Camera

        // mov rcx, [rbx+570h]
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "CINEBOT_DESTRUCTOR"),
                                        45,
                                        offsetof(fb::CinebotCamera, OwnedTransition),
                                        4));
        // cmp qword ptr [rbx+578h], 0
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "CINEBOT_POST_FRAME"),
                                        30,
                                        offsetof(fb::CinebotCamera, Updater),
                                        4));
        // mov rdx, [rbx+580h]
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "CINEBOT_STEP_CLAMPED"),
                                        42,
                                        offsetof(fb::CinebotCamera, UpdaterArg),
                                        4));
        // mov eax, [rcx+8]: the key, from the address of the mode state's TargetHandle.
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "CINEBOT_FIND_MODE"),
                                        9,
                                        offsetof(fb::CinebotModeState, Target) -
                                            offsetof(fb::CinebotModeState, TargetHandle),
                                        1));

        // Vehicle

        // mov r11, [rcx+38h]
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "ENTITY_SET_TRANSFORM"),
                                        13,
                                        offsetof(fb::ComponentEntity, Collection),
                                        1));
        // movaps xmm3, [rdi+2350h]
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "HUD_SWAY_ACCELERATION"),
                                        3,
                                        offsetof(fb::ClientRaceVehicleEntity, Acceleration),
                                        4));
        // mov rcx, [rcx+680h]
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "RVC_AFTER_ROOT_RESET"),
                                        12,
                                        offsetof(fb::ClientRaceVehicleComponent, Handler),
                                        4));
        // test byte ptr [rbx+28h], 10h
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "RVC_AFTER_ROOT_RESET"),
                                        32,
                                        offsetof(fb::GameComponent, Flags),
                                        1));
        // lea rdx, [rcx+188h]
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "AERO_COMPONENT_VTABLE"),
                                        13,
                                        offsetof(fb::ClientAnimationComponent, Writers),
                                        4));
        // lea rcx, [rbp+1D8h]: writer 2.
        static_assert(patterns::encodes(
            scan_bytes(Data::scan_entries, "FLOAT_PROPERTY_ASSIGN_CALL"),
            3,
            offsetof(fb::ClientAnimationComponent, Writers) + (2 * sizeof(fb::FloatPropertyWriter)),
            4));
        // movss [rbp+2E4h], xmm0: value 7.
        static_assert(
            patterns::encodes(scan_bytes(Data::scan_entries, "FLOAT_PROPERTY_ASSIGN_CALL"),
                              11,
                              offsetof(fb::ClientAnimationComponent, Values) + (7 * sizeof(float)),
                              4));
        // lea rbx, [rdi+30h]; mov esi, 4: the wheel state's contact effect handles.
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "EFFECT_SET_TRANSFORM_REF"),
                                        6,
                                        offsetof(fb::FxWheelState, Handles),
                                        1));
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "EFFECT_SET_TRANSFORM_REF"),
                                        8,
                                        std::tuple_size_v<decltype(fb::FxWheelState::Handles)>,
                                        4));
        // movsxd rax, dword ptr [rcx+22Ch]
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "WHEEL_INTERP_SPIN"),
                                        22,
                                        offsetof(fb::WheelNFS, SteerAxis),
                                        4));

        // Pause

        // mov rcx, [rax+68h]: the client context's peer manager.
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "CLIENT_CLOCK_REF"),
                                        10,
                                        offsetof(fb::ClientContext, Peers),
                                        1));
        // mov rcx, [rax+68h]: the server's peer.
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "SERVER_CLOCK_REF"),
                                        10,
                                        offsetof(fb::LocalServer, Peer),
                                        1));
        // mov rcx, [rcx+50h]
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "CLIENT_PHYSICS_WORLD_REF"),
                                        18,
                                        offsetof(fb::PhysicsWorld, PhysicsManager),
                                        1));
        // mov rax, [rsi+1C0h]; cmp byte ptr [rax+3Ch], 0
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "PHYSICS_ENABLE_CHECK"),
                                        3,
                                        offsetof(fb::HavokPhysicsManager, Settings),
                                        4));
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "PHYSICS_ENABLE_CHECK"),
                                        9,
                                        offsetof(fb::PhysicsSettings, Enable),
                                        1));
        // movsxd rax, dword ptr [rsi+0ECh]
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "ENTITY_UPDATE_CALL"),
                                        7,
                                        offsetof(fb::EntityUpdatePass, Realm),
                                        4));
        // mov qword ptr [rdi+3A18h], 3F800000h
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "EMITTER_MANAGER_REF"),
                                        25,
                                        offsetof(fb::EmitterManager, TimeScale),
                                        4));

        // movzx ecx, word ptr [rdx+20h]; imul ecx, [r11+16F8h]; add rcx, [r11+16F0h]
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "MIX_GROUP_PAUSE"),
                                        11,
                                        offsetof(fb::MixGroup, GroupIndex),
                                        1));
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "MIX_GROUP_PAUSE"),
                                        20,
                                        offsetof(fb::AudioMixer, GroupStride),
                                        4));
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "MIX_GROUP_PAUSE"),
                                        27,
                                        offsetof(fb::AudioMixer, GroupStates),
                                        4));
        // movzx eax, byte ptr [rcx+52h]; ...; cmp byte ptr [rcx+88h], 0
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "GINSU_RENDER_ACTIVE"),
                                        3,
                                        offsetof(fb::GinsuPlayer, Channels),
                                        1));
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "GINSU_RENDER_ACTIVE"),
                                        18,
                                        offsetof(fb::GinsuPlayer, HasData),
                                        4));
        // cmp [rcx+128h], dl
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "WIDGET_SET_SHOWN"),
                                        18,
                                        offsetof(fb::ClientRaceUIWidgetEntity, Shown),
                                        4));

        // cmp [rsi+22h], r14b
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "MAIN_PAUSE_SCALE"),
                                        12,
                                        offsetof(fb::GameMain, Paused),
                                        1));
        // mov rcx, [rcx+1C8h]
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "MENU_SELECT_TAB"),
                                        26,
                                        offsetof(fb::ClientUIMenuRootWidgetEntity, SubMenu),
                                        4));

        // Engine sound

        // ucomiss xmm0, [rbx+220h]; ...; mov eax, [rbx+224h]; movss [rbx+218h], xmm3;
        // movss [rbx+220h], xmm0; mov [rbx+21Ch], eax
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "GINSU_SLEW_RESTART"),
                                        3,
                                        offsetof(fb::GinsuPlayer, SlewTarget),
                                        4));
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "GINSU_SLEW_RESTART"),
                                        15,
                                        offsetof(fb::GinsuPlayer, Frequency),
                                        4));
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "GINSU_SLEW_RESTART"),
                                        23,
                                        offsetof(fb::GinsuPlayer, SlewRemaining),
                                        4));
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "GINSU_SLEW_RESTART"),
                                        31,
                                        offsetof(fb::GinsuPlayer, SlewTarget),
                                        4));
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "GINSU_SLEW_RESTART"),
                                        37,
                                        offsetof(fb::GinsuPlayer, SlewStart),
                                        4));

        // Trace

        // mov rax, [r14+20h]; movss xmm2, dword ptr [rax+14h]
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "AREA_ENTRY_LOAD"),
                                        3,
                                        offsetof(fb::AreaEntry, Object),
                                        1));
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "AREA_ENTRY_LOAD"),
                                        8,
                                        offsetof(fb::AreaObject, Value),
                                        1));

        // Map cursor

        // subss xmm7, [rsi+108h]
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "MAP_CURSOR_DECAY"),
                                        4,
                                        offsetof(fb::UISubMenuMapWidgetEntityData, FrictionalForce),
                                        4));
        // The cursor update addresses the widget from its second base, in rbx.
        constexpr std::size_t k_map_cursor_velocity =
            offsetof(fb::ClientUISubMenuMapWidgetEntity, CursorVelocity) -
            offsetof(fb::ClientUISubMenuWidgetEntity, SecondaryVtable);
        constexpr std::size_t k_map_cursor_position =
            offsetof(fb::ClientUISubMenuMapWidgetEntity, CursorPosition) -
            offsetof(fb::ClientUISubMenuWidgetEntity, SecondaryVtable);
        // mulps xmm0, [rbx+200h]; movaps [rbx+200h], xmm0
        static_assert(patterns::encodes(
            scan_bytes(Data::scan_entries, "MAP_CURSOR_DECAY"), 18, k_map_cursor_velocity, 4));
        static_assert(patterns::encodes(
            scan_bytes(Data::scan_entries, "MAP_CURSOR_DECAY"), 25, k_map_cursor_velocity, 4));
        // addps xmm2, [rbx+200h]; movaps [rbx+200h], xmm2
        static_assert(patterns::encodes(
            scan_bytes(Data::scan_entries, "MAP_CURSOR_IMPULSE"), 13, k_map_cursor_velocity, 4));
        static_assert(patterns::encodes(
            scan_bytes(Data::scan_entries, "MAP_CURSOR_IMPULSE"), 20, k_map_cursor_velocity, 4));
        // mulps xmm1, [rbx+200h]; ...; addps xmm1, [rbx+1D0h]; movaps [rbx+1D0h], xmm1
        static_assert(patterns::encodes(
            scan_bytes(Data::scan_entries, "MAP_CURSOR_MOVE"), 3, k_map_cursor_velocity, 4));
        static_assert(patterns::encodes(
            scan_bytes(Data::scan_entries, "MAP_CURSOR_MOVE"), 13, k_map_cursor_position, 4));
        static_assert(patterns::encodes(
            scan_bytes(Data::scan_entries, "MAP_CURSOR_MOVE"), 20, k_map_cursor_position, 4));
        // mulss xmm2, [rcx+4F4h]
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "MAP_ZOOM_STEP"),
                                        7,
                                        offsetof(fb::ClientUISubMenuMapWidgetEntity, ZoomRate),
                                        4));

        // Delayed events

        // cmp byte ptr [rcx+30h], 0
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "DELAY_ENTITY_CANCEL"),
                                        2,
                                        offsetof(fb::DelayEntity, Pending),
                                        1));
        // mov eax, [rbx+18h]; lea rcx, [updaters]; and eax, 1
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "DELAY_ENTITY_CANCEL"),
                                        70,
                                        offsetof(fb::Entity, Flags),
                                        1));
        static_assert(patterns::encodes(
            scan_bytes(Data::scan_entries, "DELAY_ENTITY_CANCEL"), 80, k_entity_flags_realm, 1));

        // Listener offset

        // movdqa xmm1, [rbx+110h]
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "LISTENER_OFFSET_APPLY"),
                                        11,
                                        offsetof(fb::AudioListener, Offset),
                                        4));

        // Movie player lock

        // The critical sections the hook logs whole.
        static_assert(sizeof(RTL_CRITICAL_SECTION) == sizeof(fb::MoviePlayer::Lock));
        static_assert(sizeof(RTL_CRITICAL_SECTION) == sizeof(fb::Renderer::Lock));
        // mov rcx, [rdi+8]; ...; mov rcx, [rdi+8]
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "MOVIE_POLL_PLAYER"),
                                        3,
                                        offsetof(fb::MovieSlot, Player),
                                        1));
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "MOVIE_POLL_PLAYER"),
                                        21,
                                        offsetof(fb::MovieSlot, Player),
                                        1));
        // lea rcx, [rbx+10h]; ...; jmp DeleteCriticalSection
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "MOVIE_PLAYER_FREE"),
                                        31,
                                        offsetof(fb::MoviePlayer, Lock),
                                        1));
        // call qword ptr [rax+30h]; ...; jmp qword ptr [rax+38h]
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "RENDER_DISPATCH"),
                                        25,
                                        offsetof(fb::RendererVtable, Lock),
                                        1));
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "RENDER_DISPATCH"),
                                        52,
                                        offsetof(fb::RendererVtable, Unlock),
                                        1));

        // Wind animation

        // addss xmm2, [rsi+8Ch]
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "WIND_RIGID_STEP"),
                                        77,
                                        offsetof(fb::RigidMeshInstance, WindPhase),
                                        4));
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "WIND_RIGID_STEP_2"),
                                        77,
                                        offsetof(fb::RigidMeshInstance, WindPhase),
                                        4));
        // addss xmm5, [rsi+134h]; addss xmm2, [rsi+134h]
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "WIND_STATIC_STEP"),
                                        34,
                                        offsetof(fb::StaticMeshInstance, WindPhase),
                                        4));
        static_assert(patterns::encodes(scan_bytes(Data::scan_entries, "WIND_STATIC_STEP_2"),
                                        34,
                                        offsetof(fb::StaticMeshInstance, WindPhase),
                                        4));

#pragma clang diagnostic pop
    } // namespace
} // namespace games::nfs::rivals
