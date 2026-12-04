#pragma once

#include <cstdint>

#include <array>
#include <optional>
#include <string_view>

#include "games/game_data.hpp"

namespace games::ac {
    /// Tag type for Assassin's Creed Syndicate.
    struct Syndicate {};
} // namespace games::ac

namespace games {
    template<>
    struct game_data<ac::Syndicate> {
        static constexpr std::string_view name     = "Syndicate"; ///< Short game name.
        static constexpr std::string_view exe_name = "ACS.exe";   ///< Host executable.

        static constexpr bool             vmprotect          = true;   ///< VMProtect-packed.
        static constexpr std::string_view vmp_section_prefix = ".UBX"; ///< `.UBX0` to `.UBX2`.

        /// Hook sites resolved from `scan_entries` at startup.
        struct ResolvedAddresses {
            /// Entry of `InitLanguageFromFile` (`sub_141882C70`), the `localization.lang`
            /// reader. Used only to find `lang_bf_write` at +0x121 when that signature misses.
            std::optional<std::uintptr_t> lang_setup;
            /// Three RIP-relative stores in `InitLanguageFromFile`: `edi` to the menu
            /// `LanguageAvailability::available`, `ebx` to the audio one and `eax` to the menu
            /// `current`. The subtitle `available` store from `esi` follows at +0x16.
            /// `LanguageUnlock` hooks here to force all three masks.
            std::optional<std::uintptr_t> lang_bf_write;
            /// Entry of `ModeList_InsertSorted`, which gets the `ModeEntry` in
            /// `rdx`. `ResolutionFix` returns to the caller, skipping the insert, for modes whose
            /// reduced aspect ratio is not on its list of standard ones.
            std::optional<std::uintptr_t> mode_insert;
            /// The `mov ecx, 0x5C4; cmp ax, cx; jnz` DS4 v1 product ID check in the controller
            /// classification chain, which stores a type code at `[rbx+0x790]`. `DS4v2Fix` lets
            /// product ID 0x09CC through as well.
            std::optional<std::uintptr_t> ds4_type_classify;
            /// Entry of `Display_EnumerateAllModes`, which `PlatformSpecsFix` stubs with `ret`.
            std::optional<std::uintptr_t> specs_enumerate_modes;
            /// Entry of `get_active_device_type` (`sub_142331CA0`), which returns the active
            /// `DeviceSlot::type`; for any device other than the keyboard, `PromptOverride`
            /// returns the configured `PromptType` device type instead.
            std::optional<std::uintptr_t> get_active_device_type;
            /// The `jnz` after `cmp byte ptr [rcx+0x104], 0` that skips the camera lerp when the
            /// game's own flag is set; `CameraSmoothing` turns it into `jmp` while
            /// `DisableCameraSmoothing` is on.
            std::optional<std::uintptr_t> camera_smoothing_jnz;
            /// The `jae` that skips the frame limiter's wait loop when the value just stored at
            /// `[rbx+0x78]` is not below `[rbx+0x70]`; `FPSUnlock` turns it into `jmp` to
            /// uncap. The 6-byte `je` 10 bytes before it is NOPed while a cap is set.
            std::optional<std::uintptr_t> fps_sleep_branch;
            /// The `mulss xmm0, [rip+disp32]` whose operand is the frame-time constant in
            /// milliseconds (32.3333 in stock); `FPSUnlock` rewrites the constant.
            std::optional<std::uintptr_t> fps_frame_time;
            /// The `mov rcx, [rip+disp32]` in the aspect recompute (`sub_141D235C0`) after it fills
            /// block C. `AspectRatioFix` replays it, writes its ratio into block C and mirrors that
            /// ratio and the gates into block A.
            std::optional<std::uintptr_t> aspect_recompute;
        };

        // clang-format off
        static constexpr auto scan_entries = std::to_array<ScanEntry<ResolvedAddresses>>({
            {.name="LANG_SETUP",             .field=&ResolvedAddresses::lang_setup,             .offset=0x00, .bytes="40 55 53 48 8B EC 48 83 EC 48 45 33 C9 48 89 74 24 40 48 8D 15"},
            {.name="LANG_BF_WRITE",          .field=&ResolvedAddresses::lang_bf_write,          .offset=0x00, .bytes="89 3D ? ? ? ? 89 1D ? ? ? ? 89 05"},
            {.name="MODE_INSERT",            .field=&ResolvedAddresses::mode_insert,            .offset=0x00, .bytes="4C 8B DC 49 89 5B ? 57 48 83 EC ? 4C 8B 41 ? 48 8B 41 ? 48 8B DA 48 8B F9 4C 3B C0 0F 82 ? ? ? ? 4D 85 C0 0F 84 ? ? ? ? 48 8B 49 ? 48 3B D1 0F 82 ? ? ? ? 48 8D 04 40"},
            {.name="DS4_TYPE_CLASSIFY",      .field=&ResolvedAddresses::ds4_type_classify,      .offset=0x00, .bytes="B9 C4 05 00 00 66 3B C1 75 ? C7 83 90 07 00 00 0B 00 00 00"},
            {.name="SPECS_ENUM_MODES",       .field=&ResolvedAddresses::specs_enumerate_modes,  .offset=0x00, .bytes="48 8B C4 55 48 8D 68 ? 48 81 EC ? ? ? ? 48 89 58 ? 48 89 70 ? 48 89 78 ? 4C 89 60 ? 45 33 E4"},
            {.name="GET_ACTIVE_DEVICE_TYPE", .field=&ResolvedAddresses::get_active_device_type, .offset=0x00, .bytes="48 8B 41 ? 48 8B 50 ? 8B 8A ? ? ? ? 48 8B 82"},
            {.name="CAMERA_SMOOTHING_JNZ",   .field=&ResolvedAddresses::camera_smoothing_jnz,   .offset=0x00, .bytes="75 ? 80 7D ? ? 75 ? 48 8B D9"},
            {.name="FPS_SLEEP_BRANCH",       .field=&ResolvedAddresses::fps_sleep_branch,       .offset=0x0E, .bytes="48 89 43 78 0F 84 ? ? ? ? 48 3B 43 70 73"},
            {.name="FPS_FRAME_TIME",         .field=&ResolvedAddresses::fps_frame_time,         .offset=0x1C, .bytes="48 03 F8 48 8B 05 ? ? ? ? F3 48 0F 2A C0 48 85 C0 79 08 F3 0F 58 05 ? ? ? ? F3 0F 59 05"},
            {.name="ASPECT_RECOMPUTE",       .field=&ResolvedAddresses::aspect_recompute,       .offset=0x00, .bytes="48 8B 0D ? ? ? ? 48 8B 01 80 B8 ? ? ? ? ? 74 ? 44 8B C7 8B D6 48 8B CB E8 ? ? ? ? 48 8B 0D"},
        });
        // clang-format on
    };
} // namespace games
