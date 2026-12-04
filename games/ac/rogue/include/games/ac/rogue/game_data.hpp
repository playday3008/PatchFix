#pragma once

#include <cstdint>

#include <array>
#include <optional>
#include <string_view>

#include "games/game_data.hpp"

namespace games::ac {
    /// Tag type for Assassin's Creed Rogue.
    struct Rogue {};
} // namespace games::ac

namespace games {
    template<>
    struct game_data<ac::Rogue> {
        /// Short name of the game, required by `ValidGameData`.
        static constexpr std::string_view name = "Rogue";
        /// Executable the plugin expects to be loaded into, compared case-sensitively by
        /// `games::run`.
        static constexpr std::string_view exe_name = "ACC.exe";

        /// The 16:9 aspect the engine hard-codes in its viewport and UI fits.
        static constexpr float k_default_aspect = 16.0F / 9.0F;
        /// 9/16, the reciprocal of `k_default_aspect`.
        static constexpr float k_inv_default_aspect = 9.0F / 16.0F;
        /// 1/1280; the stock UI fit scales the UI by fitted width over 1280.
        static constexpr float k_inv_base_width = 1.0F / 1280.0F;
        /// 1/720; the stock UI fit scales the UI by fitted height over 720.
        static constexpr float k_inv_base_height = 1.0F / 720.0F;
        /// Zoom whose `2 * atan` is the 16:9 reference angle in `compute_hor_plus_correction`.
        static constexpr float k_fov_base_zoom = 0.768F;
        /// Display aspect at or above which `MultiMonitor::Auto` sets the multi-monitor flag.
        static constexpr float k_triple_screen_threshold = 4.0F;
        /// Tolerance for float comparisons in `compute_hor_plus_correction`.
        static constexpr float k_float_tolerance = 1e-6F;

        /// Hook sites resolved from `scan_entries` at startup.
        struct ResolvedAddresses {
            /// The `movss xmm0, [rip+disp32]` loading 9/16 ahead of `divss xmm0, xmm1` in the
            /// viewport fit, with the `DisplayManager` in `rax`; `ViewportFitting` loads the
            /// inverse of the target aspect instead.
            std::optional<std::uintptr_t> viewport_ratio_load;
            /// The `mulss xmm4, [rip+disp32]` by 16/9 in the same viewport fit; `ViewportFitting`
            /// multiplies by the target aspect instead.
            std::optional<std::uintptr_t> viewport_ratio_mul;
            /// The `comiss xmm8, xmm9` that starts the stock UI fit, which picks the 16:9 box
            /// inside the viewport and derives the UI scale in `xmm4` from it; `ViewportScaling`
            /// replaces the whole range.
            std::optional<std::uintptr_t> scaling_branch_start;
            /// The `mov rcx, [rbx+20h]` where both arms of that UI fit rejoin, 0x52 bytes after
            /// `scaling_branch_start`; the end of the replaced range.
            std::optional<std::uintptr_t> scaling_branch_end;
            /// The `comiss xmm1, xmm0; jae; mov edx, esi` in the display settings update that picks
            /// the value stored to `DisplayManager::multi_monitor_flag`; `DisplayDetection` sets
            /// `edx` from `MultiMonitor` instead.
            std::optional<std::uintptr_t> display_flag;
            /// The `movss [rbx+40h], xmm6` that stores `View::fov`; `FOVCorrection`
            /// stores the corrected FOV instead.
            std::optional<std::uintptr_t> fov_store;
            /// The 16:9 fit at `movaps xmm2, xmm0; mulss xmm2, [rip+disp32]`, which rescales one
            /// component of the `Vec2f` at `r10` and returns; `ViewportFitting` skips it while
            /// enabled.
            std::optional<std::uintptr_t> coord_transform;
            /// The `movss [rsp+30h], xmm1` that starts storing the two UI offsets to `[rsp+30h]`
            /// and `[rsp+34h]`, the second halved by `mulss`; `ViewportScaling` scales both by one
            /// minus the active stretch.
            std::optional<std::uintptr_t> scaling_offsets;
            /// The `mov byte [rcx+2C0h], 0` that clears `WhiteRoomManager::pause_flag`;
            /// `GameStateHook` sets `is_in_game()` here.
            std::optional<std::uintptr_t> game_unpause;
            /// The `mov byte [r8+2C0h], 1` that sets `WhiteRoomManager::pause_flag`;
            /// `GameStateHook` clears `is_in_game()` here.
            std::optional<std::uintptr_t> game_pause;
            /// A second `mov byte [rdi+2C0h], 1` that sets `WhiteRoomManager::pause_flag`, handled
            /// like `game_pause`.
            std::optional<std::uintptr_t> game_pause2;
            /// The `call GetLanguage` in `mov ecx, ebx; call SetAudioLanguage; call GetLanguage`
            /// near the end of `InitLanguageFromFile`; only read for the address of
            /// `g_uiLanguage`.
            std::optional<std::uintptr_t> get_ui_language_call;
            /// The displacement of the `mov [rip+disp32], edi` in `InitLanguageFromFile` that
            /// stores the menu `LanguageAvailability::available`, which the UI and subtitle
            /// languages share; only read for that global.
            std::optional<std::uintptr_t> menu_languages;
            /// The displacement of the `mov [rip+disp32], ebx` that stores the audio one; only read
            /// for that global.
            std::optional<std::uintptr_t> audio_languages;
            /// The displacement of the `mov eax, [rip+disp32]` in `GetLanguageIndex` that loads
            /// `g_languageIndex`, the install language; only read for that global.
            std::optional<std::uintptr_t> language_index;
            /// A thunk that loads the `FrameTiming` global into `rcx` and jumps to
            /// `UpdateFrameTiming`; only read for the address of that global.
            std::optional<std::uintptr_t> fps_timing_ptr;
            /// The `mulss xmm0, [rip+disp32]` in `UpdateFrameTiming` whose operand is the frame
            /// deadline period in milliseconds; `FPSUnlock` rewrites the constant.
            std::optional<std::uintptr_t> fps_cap_mulss;
            /// A function that loads `g_pGameState` and clears `WhiteRoomManager::cleanup_flag`;
            /// only read for the address of that global.
            std::optional<std::uintptr_t> game_state_global;
            /// The displacement of the `mov [rip+disp32], rcx` in `LocalizationManager::Init` that
            /// stores `this`; only read for that global.
            std::optional<std::uintptr_t> loc_manager;
            /// The `call` in `LocalizationManager::Init` that loads the strings of one `LocSlot`;
            /// `LanguageUnlock` calls it to switch the UI language at runtime.
            std::optional<std::uintptr_t> loc_reload_call;
            /// The `call` in the options apply handler that saves the install language to the
            /// registry as `Language`; `LanguageUnlock` calls the callee to save `UILanguage`.
            std::optional<std::uintptr_t> save_language_call;
            /// Entry of the display mode getter, which indexes the 28-byte mode entries with no
            /// bounds check; `ModeIndexGuard` clamps the index.
            std::optional<std::uintptr_t> mode_get_by_index;
            /// Entry of the display mode list builder; `FullModeList` replaces it with a list of
            /// every mode of at least 800x600 the output reports.
            std::optional<std::uintptr_t> mode_list_build;
            /// The `mov r8, [rip+disp32]` loading the allocator ahead of the `call` to the vector
            /// reserve helper inside the mode list builder; only read for the allocator global and
            /// the helper's address.
            std::optional<std::uintptr_t> mode_list_reserve_site;
            /// The `mov rax, [rip+disp32]` loading the `CameraProxy` global, followed by the load
            /// of its `CameraFXInterface` at +0x38; only read for the address of that global.
            std::optional<std::uintptr_t> camera_proxy_load;
            /// The `mov rax, [rbx+8]` in the sequence track dispatcher, right after the call that
            /// returns the track's fade weight in `xmm0`; `CameraLean` scales that weight for
            /// additive tracks bound to `CameraFXInterface`.
            std::optional<std::uintptr_t> track_weight_site;
            /// The `movaps [rsp+0C0h], xmm8` near the start of the camera interpolation, which runs
            /// once per rendered frame; `CameraLean` samples the frame time here.
            std::optional<std::uintptr_t> camera_interpolate;
            /// The `mov rbx, [rsp+40h]` in the DirectInput manager's input update, after the call
            /// that takes the `DIMOUSESTATE` at `rdi+22180h` in `r8` and the call that follows
            /// it; `MouseSmoothing` rewrites `lX` and `lY` there before the event consumers read
            /// them.
            std::optional<std::uintptr_t> mouse_state_update;
        };

        /// Signature of the display mode list builder's entry, scanned for both `mode_list_build`
        /// and `mode_list_reserve_site` (at +0x304).
        static constexpr std::string_view k_mode_list_build_sig =
            "48 89 4C 24 08 55 56 57 41 54 48 8D 6C 24 ? 48 81 EC 88 00 00 00 48 8B F1 45 33 "
            "E4 4C 8D 45 ? 66 44 89 A1 B2 01 00 00";

        /// The file path's `movzx eax, [rsp+..]` and stores of the UI and audio masks.
        static constexpr std::string_view k_language_file_stores_sig =
            "0F B6 44 24 ? 89 3D ? ? ? ? 89 1D ? ? ? ? 89 05";
        /// `LocalizationManager::Init` up to and including its first string reload call.
        static constexpr std::string_view k_loc_init_sig =
            "40 53 48 83 EC ? 48 8B D9 48 89 0D ? ? ? ? E8 ? ? ? ? 45 33 C9 33 D2 48 8B CB 44 8B "
            "C0 E8 ? ? ? ?";

        // clang-format off
        static constexpr auto scan_entries = std::to_array<ScanEntry<ResolvedAddresses>>({
            {.name="VIEWPORT_RATIO_LOAD", .field=&ResolvedAddresses::viewport_ratio_load,    .offset=0x05,  .bytes="0F 28 E8 EB ? F3 0F 10 05 ? ? ? ? F3 0F 5E C1 F3 0F 59 C4"},
            {.name="VIEWPORT_RATIO_MUL",  .field=&ResolvedAddresses::viewport_ratio_mul,     .offset=0x00,  .bytes="F3 0F 59 25 ? ? ? ? EB ? 0F 28 E5"},
            {.name="SCALING_BRANCH",      .field=&ResolvedAddresses::scaling_branch_start,   .offset=0x00,  .bytes="45 0F 2F C1 41 0F 28 F0 41 0F 28 F9 76 ? 41 0F 28 F8 F3 0F 59 3D"},
            {.name="SCALING_BRANCH",      .field=&ResolvedAddresses::scaling_branch_end,     .offset=0x52,  .bytes="45 0F 2F C1 41 0F 28 F0 41 0F 28 F9 76 ? 41 0F 28 F8 F3 0F 59 3D"},
            {.name="DISPLAY_FLAG",        .field=&ResolvedAddresses::display_flag,           .offset=0x00,  .bytes="0F 2F C8 73 ? 8B D6 F3 0F 59 15"},
            {.name="FOV_STORE",           .field=&ResolvedAddresses::fov_store,              .offset=0x05,  .bytes="89 43 40 EB 05 F3 0F 11 73 40 48 8D 54 24 40"},
            {.name="COORD_TRANSFORM",     .field=&ResolvedAddresses::coord_transform,        .offset=0x00,  .bytes="0F 28 D0 F3 0F 59 15 ? ? ? ? 0F 2F CA 77"},
            {.name="SCALING_OFFSETS",     .field=&ResolvedAddresses::scaling_offsets,        .offset=0x00,  .bytes="F3 0F 11 4C 24 30 F3 0F 59 05 ? ? ? ? F3 0F 11 44 24 34"},
            {.name="GAME_UNPAUSE",        .field=&ResolvedAddresses::game_unpause,           .offset=0x00,  .bytes="C6 81 C0 02 00 00 00 48 8B 91 90 02 00 00 48 8B D9"},
            {.name="GAME_PAUSE",          .field=&ResolvedAddresses::game_pause,             .offset=0x11,  .bytes="48 C1 E1 20 48 C1 F9 3F 48 23 08 48 39 4A 18 75 08 41 C6 80 C0 02 00 00 01"},
            {.name="GAME_PAUSE2",         .field=&ResolvedAddresses::game_pause2,            .offset=0x06,  .bytes="48 39 46 18 75 ? C6 87 C0 02 00 00 01 48 8B 74 24"},
            {.name="GET_UI_LANGUAGE",     .field=&ResolvedAddresses::get_ui_language_call,   .offset=0x07,  .bytes="8B CB E8 ? ? ? ? E8 ? ? ? ? 8B C8 E8 ? ? ? ?"},
            {.name="MENU_LANGUAGES",      .field=&ResolvedAddresses::menu_languages,         .offset=0x07,  .bytes=k_language_file_stores_sig},
            {.name="AUDIO_LANGUAGES",     .field=&ResolvedAddresses::audio_languages,        .offset=0x0D,  .bytes=k_language_file_stores_sig},
            {.name="LANGUAGE_INDEX",      .field=&ResolvedAddresses::language_index,         .offset=0x06,  .bytes="48 83 EC 28 8B 05 ? ? ? ? 83 F8 17 7C"},
            {.name="FPS_TIMING_PTR",      .field=&ResolvedAddresses::fps_timing_ptr,         .offset=0x0C,  .bytes="C3 CC CC CC CC CC CC CC CC CC CC CC 48 8B 0D ? ? ? ? E9"},
            {.name="FPS_CAP_MULSS",       .field=&ResolvedAddresses::fps_cap_mulss,          .offset=0x15,  .bytes="48 8B 05 ? ? ? ? F3 48 0F 2A C0 48 85 C0 79 04 F3 0F 58 C1 F3 0F 59 05 ? ? ? ? 33 D2 0F 2F C7"},
            {.name="GAME_STATE_GLOBAL",   .field=&ResolvedAddresses::game_state_global,      .offset=0x00,  .bytes="48 8B 05 ? ? ? ? C6 80 C8 02 00 00 00 C3"},
            {.name="LOC_MANAGER",         .field=&ResolvedAddresses::loc_manager,            .offset=0x0C,  .bytes=k_loc_init_sig},
            {.name="LOC_RELOAD",          .field=&ResolvedAddresses::loc_reload_call,        .offset=0x20,  .bytes=k_loc_init_sig},
            {.name="SAVE_LANGUAGE",       .field=&ResolvedAddresses::save_language_call,     .offset=0x06,  .bytes="8B CB 44 89 4F 14 E8 ? ? ? ?"},
            {.name="MODE_GET_BY_INDEX",   .field=&ResolvedAddresses::mode_get_by_index,      .offset=0x00,  .bytes="4C 8B 91 08 0A 00 00 6B D2 1C 66 0F EF C9 66 0F EF C0 49 8B 82 A8 01 00 00"},
            {.name="MODE_LIST_BUILD",     .field=&ResolvedAddresses::mode_list_build,        .offset=0x000, .bytes=k_mode_list_build_sig},
            {.name="MODE_LIST_RESERVE",   .field=&ResolvedAddresses::mode_list_reserve_site, .offset=0x304, .bytes=k_mode_list_build_sig},
            {.name="CAMERA_PROXY_LOAD",   .field=&ResolvedAddresses::camera_proxy_load,      .offset=0x00,  .bytes="48 8B 05 ? ? ? ? 49 8B F9 49 8B F0 48 8B 58 38"},
            {.name="TRACK_WEIGHT_SITE",   .field=&ResolvedAddresses::track_weight_site,      .offset=0x05,  .bytes="E8 ? ? ? ? 48 8B 43 08 8B 08 0F 28 D0 83 E1 07"},
            {.name="CAMERA_INTERPOLATE",  .field=&ResolvedAddresses::camera_interpolate,     .offset=0x00,  .bytes="44 0F 29 84 24 ? ? ? ? 44 0F 28 C0 E8"},
            {.name="MOUSE_STATE_UPDATE",  .field=&ResolvedAddresses::mouse_state_update,     .offset=0x01E, .bytes="4C 8D 87 80 21 02 00 48 8D 97 A8 23 02 00 48 8B CF E8 ? ? ? ? 48 8B CF E8 ? ? ? ? 48 8B 5C 24 40 0F 57 F6 48 85 F6"},
        });
        // clang-format on
    };
} // namespace games
