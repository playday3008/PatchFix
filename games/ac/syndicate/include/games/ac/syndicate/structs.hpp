#pragma once

#include <cstddef>
#include <cstdint>

#include <array>
#include <span>

#include <guiddef.h>
#include <dinput.h>

#include "games/ac/syndicate/language.hpp"

namespace games::ac::syndicate {
    /// Engine growable array header that follows the data pointer: capacity and flags, then the
    /// count. The game reads the whole header as a dword and masks the capacity with 0x3FFF.
    /// The generic array destructors (for example `sub_140010770`) test both flags.
    struct ArrayHeader {
        std::uint16_t capacity : 14; ///< +0x00, bits 0-13
        /// +0x00, bit 14. The destructors run the element destructors only when this is clear.
        std::uint16_t no_destruct : 1;
        /// +0x00, bit 15. The destructors and the buffer swap the reserve uses (`sub_1422BD330`)
        /// free the buffer only when this is clear.
        std::uint16_t no_free : 1;
        std::uint16_t count; ///< +0x02
    };
    static_assert(0x02 == offsetof(ArrayHeader, count));
    static_assert(0x04 == sizeof(ArrayHeader));

    /// Display mode entry passed to `ModeList_InsertSorted` (0x141C72310). Both producers, the
    /// DXGI path (`Display_ProcessDXGIOutput`) and the D3D9 path (`sub_141C6DCA0`), build it on the
    /// stack over vtable 0x144177DF8, which has no reflection getter, so the engine has no name for
    /// it.
    struct ModeEntry {
        const void   *vtable;         ///< +0x00
        std::uint32_t width;          ///< +0x08
        std::uint32_t height;         ///< +0x0C
        std::uint32_t bits_per_pixel; ///< +0x10, 32 from both producers
        /// +0x14. Hz: rounded from the DXGI rational, or the D3D9 mode's value as is.
        std::uint32_t refresh_rate;
    };
    static_assert(0x00 == offsetof(ModeEntry, vtable));
    static_assert(0x08 == offsetof(ModeEntry, width));
    static_assert(0x0C == offsetof(ModeEntry, height));
    static_assert(0x10 == offsetof(ModeEntry, bits_per_pixel));
    static_assert(0x14 == offsetof(ModeEntry, refresh_rate));
    static_assert(0x18 == sizeof(ModeEntry));

    /// Reflected engine base of every input device and of `DeviceManager`, 0x790 bytes (base ctor
    /// `sub_14231D040`). Left opaque: nothing here reads its fields.
    struct Pad;

#pragma pack(push, 1)
    /// Per-device entry in `DeviceManager::slots` (568 bytes each), populated by
    /// `register_device_slot` (`sub_1423219B0`). Packed, since `bindings` at +0x22C is not 8-byte
    /// aligned.
    struct DeviceSlot {
        /// Kind of input device, passed to `register_device_slot`. The DirectInput kinds come
        /// from the device's classification at its +0x790 (`sub_14232B370`): 1 to 5 is a known
        /// pad, 0xA a DualShock 3, 0xB a DualShock 4. The slot stores it as a dword, hence the
        /// base type.
        // NOLINTNEXTLINE(performance-enum-size,readability-enum-initial-value)
        enum class Type : std::uint32_t {
            KeyboardMouse  = 0,
            DirectInput    = 1, ///< DirectInput device of any other classification.
            XInput         = 2, ///< "XBOX 360 For Windows (Controller)".
            DirectInputPad = 3, ///< DirectInput pad of classification 1 to 5.
            DualShock3     = 4, ///< VID 0x054C, PID 0x0268.
            /// VID 0x054C, PID 0x05C4; with `DS4v2Fix` also the v2 revision, PID 0x09CC.
            DualShock4 = 5,
            _count,
        };

        Pad                     *device;     ///< +0x000
        Type                     type;       ///< +0x008
        std::array<wchar_t, 260> name;       ///< +0x00C, device display name
        std::uint16_t            vendor_id;  ///< +0x214
        std::uint16_t            product_id; ///< +0x216
        /// +0x218. XInput controller index 0 to 3 for `Type::XInput`, -1 otherwise. The
        /// initial active-device pick (`sub_142343D40`) passes it to an XInput query per slot.
        std::int32_t xinput_user_index;
        GUID         guid;            ///< +0x21C, DirectInput device GUID
        void        *bindings;        ///< +0x22C, action-map bindings, 0x5358 each
        ArrayHeader  bindings_header; ///< +0x234
    };
#pragma pack(pop)
    static_assert(0x000 == offsetof(DeviceSlot, device));
    static_assert(0x008 == offsetof(DeviceSlot, type));
    static_assert(0x00C == offsetof(DeviceSlot, name));
    static_assert(0x214 == offsetof(DeviceSlot, vendor_id));
    static_assert(0x216 == offsetof(DeviceSlot, product_id));
    static_assert(0x218 == offsetof(DeviceSlot, xinput_user_index));
    static_assert(0x21C == offsetof(DeviceSlot, guid));
    static_assert(0x22C == offsetof(DeviceSlot, bindings));
    static_assert(0x234 == offsetof(DeviceSlot, bindings_header));
    static_assert(0x238 == sizeof(DeviceSlot));

#pragma pack(push, 1)
    /// Input device manager, 0x7D0 bytes (allocated in `sub_142333EE0`, ctor `sub_14231D520`,
    /// vtable 0x144146B20). It derives from the reflected `Pad` (0x790 bytes) without a
    /// reflection record of its own, so the engine has no name for it. Its slots are appended by
    /// `register_device_slot` (`sub_1423219B0`): keyboard slots first, then XInput, then
    /// DirectInput. Packed, since `slots` at +0x79C is not 8-byte aligned. Not fully mapped.
    struct DeviceManager {
        // NOLINTBEGIN(misc-non-private-member-variables-in-classes)
        std::array<std::byte, 0x790> _pad000;
        /// +0x790. The keyboard and mouse device, the ctor argument; also slot 0's device.
        Pad              *keyboard_mouse_device;
        std::uint32_t     active_device_index; ///< +0x798, index into `slots`
        const DeviceSlot *slots;               ///< +0x79C
        ArrayHeader       slots_header;        ///< +0x7A4
        /// +0x7A8. Number of keyboard slots, so also the first XInput slot index.
        std::uint32_t               xinput_begin;
        std::uint32_t               xinput_end;   ///< +0x7AC, one past the last XInput slot
        std::uint32_t               dinput_count; ///< +0x7B0, DirectInput slots
        std::array<std::byte, 0x1C> _pad7b4;
        // NOLINTEND(misc-non-private-member-variables-in-classes)

        /// Slot of the active device, or null when the index is past the slot count. The game's
        /// own getter (`sub_142331CA0`) skips this check; its bounds-checked siblings
        /// (`sub_14232EE20`) compare against the count the same way.
        [[nodiscard]] auto active_slot() const -> const DeviceSlot * {
            if (active_device_index >= slots_header.count) {
                return nullptr;
            }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunsafe-buffer-usage-in-container"
            const std::span all(slots, slots_header.count);
#pragma clang diagnostic pop
            return &all.subspan(active_device_index).front();
        }
    };
#pragma pack(pop)
    static_assert(0x790 == offsetof(DeviceManager, keyboard_mouse_device));
    static_assert(0x798 == offsetof(DeviceManager, active_device_index));
    static_assert(0x79C == offsetof(DeviceManager, slots));
    static_assert(0x7A4 == offsetof(DeviceManager, slots_header));
    static_assert(0x7A8 == offsetof(DeviceManager, xinput_begin));
    static_assert(0x7AC == offsetof(DeviceManager, xinput_end));
    static_assert(0x7B0 == offsetof(DeviceManager, dinput_count));
    static_assert(0x7D0 == sizeof(DeviceManager));

    /// Input system state, 0xA8 bytes, allocated by the `InputContext` base ctor and built by
    /// `sub_14231D210`. Not reflected. Not fully mapped.
    struct InputSystemState {
        /// +0x00. The wide interface: `IID_IDirectInput8W` is the only DirectInput 8 IID in the
        /// image, and without `UNICODE` the `IDirectInput8` macro would name the ANSI one.
        IDirectInput8W             *direct_input;
        DeviceManager              *device_manager;        ///< +0x08
        Pad                        *keyboard_mouse_device; ///< +0x10, same as the manager's
        std::array<std::byte, 0x90> _pad18;
    };
    static_assert(0x00 == offsetof(InputSystemState, direct_input));
    static_assert(0x08 == offsetof(InputSystemState, device_manager));
    static_assert(0x10 == offsetof(InputSystemState, keyboard_mouse_device));
    static_assert(0xA8 == sizeof(InputSystemState));

    /// Top-level input singleton at `qword_147333CB8`, 0x78 bytes (vtable 0x144146CE0 over the
    /// base ctor `sub_14231D290`), passed as `rcx` to `get_active_device_type` (`sub_142331CA0`).
    /// Not reflected. Not fully mapped.
    struct InputContext {
        const void                 *vtable; ///< +0x00
        std::array<std::byte, 0x08> _pad08;
        InputSystemState           *state; ///< +0x10
        std::array<std::byte, 0x60> _pad18;
    };
    static_assert(0x00 == offsetof(InputContext, vtable));
    static_assert(0x10 == offsetof(InputContext, state));
    static_assert(0x78 == sizeof(InputContext));

    /// One of the three parallel aspect blocks in `DX11ViewSurface`.
    struct AspectBlock {
        std::uint8_t  gate_primary;   ///< +0x00, selects `ratio_primary` over `ratio_fallback`
        std::uint8_t  gate_odd;       ///< +0x01
        std::uint8_t  gate_secondary; ///< +0x02, second half of the selector
        std::uint8_t  _pad03;         ///< +0x03
        float         ratio_primary;  ///< +0x04
        float         ratio_fallback; ///< +0x08
        float         tile_count;     ///< +0x0C, divided by in `sub_141D23260`
        std::uint32_t tiles_x;        ///< +0x10
        std::uint32_t tiles_y;        ///< +0x14
    };
    static_assert(0x00 == offsetof(AspectBlock, gate_primary));
    static_assert(0x01 == offsetof(AspectBlock, gate_odd));
    static_assert(0x02 == offsetof(AspectBlock, gate_secondary));
    static_assert(0x04 == offsetof(AspectBlock, ratio_primary));
    static_assert(0x08 == offsetof(AspectBlock, ratio_fallback));
    static_assert(0x0C == offsetof(AspectBlock, tile_count));
    static_assert(0x10 == offsetof(AspectBlock, tiles_x));
    static_assert(0x14 == offsetof(AspectBlock, tiles_y));
    static_assert(0x18 == sizeof(AspectBlock));

    /// Engine view surface, 0x980 bytes (allocated in `sub_141D4C0E0`, ctor `sub_141D0F5A0`,
    /// vtable 0x142D37890), created by `::Graphic::CreateEngineViewSurface` and stored at
    /// `qword_147170F78`. Not reflected; named from the engine's own profiler label
    /// "DX11ViewSurface::PreRender". `DisplayMode_ComputeViewport` (`sub_141D23260`, slot 5)
    /// takes the ratio from block A and the reference aspect, `gate_odd` and `tile_count` from
    /// block C; the recompute (`sub_141D235C0`) writes block C. Only its two multi-monitor
    /// topology paths, AMD SLS (`sub_141D490C0`) and `sub_141D49760`, ever write A, so on a
    /// single monitor A keeps its 16:9 initialisation and the viewport is never corrected. Not
    /// fully mapped.
    struct DX11ViewSurface {
        const void                  *vtable; ///< +0x000
        std::array<std::byte, 0x90C> _pad008;
        float                        viewport_width;  ///< +0x914
        float                        viewport_height; ///< +0x918
        float                        offset_x;        ///< +0x91C, pillarbox
        float                        offset_y;        ///< +0x920, letterbox
        /// +0x924. Set by `DisplayMode_ComputeViewport` when it takes one of its adjustment paths
        /// or block C's `gate_odd` is set, cleared otherwise; read through `sub_141D49040`.
        std::uint8_t                viewport_adjusted;
        std::array<std::byte, 0x03> _pad925;
        AspectBlock                 active;   ///< +0x928, block A, the ratio the consumer uses
        AspectBlock                 sls;      ///< +0x940, block B, AMD SLS only
        AspectBlock                 computed; ///< +0x958, block C, written by the recompute
        /// +0x970. Set once the SLS path (`sub_141D490C0`) has filled block B from ADL; while set,
        /// that path keeps B, even when the ADL query fails, and copies it to A. The ctor and
        /// `sub_141D5CCD0` clear it before they call the recompute.
        std::uint8_t                sls_filled;
        std::array<std::byte, 0x0F> _pad971;
    };
    static_assert(0x000 == offsetof(DX11ViewSurface, vtable));
    static_assert(0x914 == offsetof(DX11ViewSurface, viewport_width));
    static_assert(0x918 == offsetof(DX11ViewSurface, viewport_height));
    static_assert(0x91C == offsetof(DX11ViewSurface, offset_x));
    static_assert(0x920 == offsetof(DX11ViewSurface, offset_y));
    static_assert(0x924 == offsetof(DX11ViewSurface, viewport_adjusted));
    static_assert(0x928 == offsetof(DX11ViewSurface, active));
    static_assert(0x940 == offsetof(DX11ViewSurface, sls));
    static_assert(0x958 == offsetof(DX11ViewSurface, computed));
    static_assert(0x970 == offsetof(DX11ViewSurface, sls_filled));
    static_assert(0x980 == sizeof(DX11ViewSurface));

    /// Languages available in one category and the one in use: the menu global at 0x146E150D8,
    /// subtitles at 0x146E16148 and audio at 0x146E16C98, written by `InitLanguageFromFile`
    /// (`sub_141882C70`). Each sits right before an unrelated class's reflection record.
    struct LanguageAvailability {
        LanguageMask available; ///< +0x00
        /// +0x04. `Language` index in use. The setter (`sub_141882930`) takes a requested
        /// language only when it is in `available`; readers fall back to this one otherwise.
        std::uint32_t current;
    };
    static_assert(0x00 == offsetof(LanguageAvailability, available));
    static_assert(0x04 == offsetof(LanguageAvailability, current));
    static_assert(0x08 == sizeof(LanguageAvailability));
    static_assert(sizeof(LanguageMask) == sizeof(std::uint32_t), "the game stores masks as dwords");
} // namespace games::ac::syndicate
