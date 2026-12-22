// Layout offsets that signatures embed, checked against the generated structs, so a regenerated
// header that moves a field fails the build instead of a signature silently going stale.

#include <cstddef>

#include "core/patterns/encodes.hpp"

#include "games/game_data.hpp"

#include "games/nfs/rivals/game_data.hpp"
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

#pragma clang diagnostic pop
    } // namespace
} // namespace games::nfs::rivals
