#pragma once

#include <cstddef>
#include <cstdint>

#include <array>

#include <guiddef.h>

namespace games::ac::syndicate {
    /// Display mode entry passed to `ModeList_InsertSorted` (0x141C72310).
    struct ModeEntry {
        std::uintptr_t vtable;       ///< +0x00
        std::uint32_t  width;        ///< +0x08
        std::uint32_t  height;       ///< +0x0C
        std::uint32_t  refresh_rate; ///< +0x10
        std::uint32_t  format;       ///< +0x14
    };
    static_assert(0x08 == offsetof(ModeEntry, width));
    static_assert(0x0C == offsetof(ModeEntry, height));
    static_assert(0x10 == offsetof(ModeEntry, refresh_rate));
    static_assert(0x14 == offsetof(ModeEntry, format));
    static_assert(0x18 == sizeof(ModeEntry));

#pragma pack(push, 1)
    /// Per-device entry in `DeviceManager::slot_array` (568 bytes each), populated by
    /// `register_device_slot` (`sub_1423219B0`). Packed, since `bindings_ptr` at +0x22C is not
    /// 8-byte aligned.
    struct DeviceSlot {
        void                    *device_obj;     ///< +0x000, vtable-based device driver object
        std::uint32_t            device_type;    ///< +0x008, 0=keyboard 2=xbox 4=ps3 5=ds4
        std::array<wchar_t, 260> name;           ///< +0x00C, device display name
        std::uint16_t            vendor_id;      ///< +0x214
        std::uint16_t            product_id;     ///< +0x216
        std::int32_t             xbox_subtype;   ///< +0x218, -1 if not xbox
        GUID                     guid;           ///< +0x21C, DirectInput device GUID
        void                    *bindings_ptr;   ///< +0x22C, action-map binding array
        std::uint16_t            bindings_cap;   ///< +0x234
        std::uint16_t            bindings_count; ///< +0x236
    };
#pragma pack(pop)
    static_assert(0x008 == offsetof(DeviceSlot, device_type));
    static_assert(0x00C == offsetof(DeviceSlot, name));
    static_assert(0x214 == offsetof(DeviceSlot, vendor_id));
    static_assert(0x216 == offsetof(DeviceSlot, product_id));
    static_assert(0x218 == offsetof(DeviceSlot, xbox_subtype));
    static_assert(0x21C == offsetof(DeviceSlot, guid));
    static_assert(0x22C == offsetof(DeviceSlot, bindings_ptr));
    static_assert(0x236 == offsetof(DeviceSlot, bindings_count));
    static_assert(0x238 == sizeof(DeviceSlot));

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunsafe-buffer-usage"
    /// Input device manager, which holds the device slot ring buffer. Reached through
    /// `InputSystemState::device_manager` (`sub_14234F870` tick fn). Not fully defined: 0x7C0+
    /// bytes with a misaligned pointer at +0x79C.
    struct DeviceManager {
        // NOLINTBEGIN(cppcoreguidelines-pro-type-reinterpret-cast,cppcoreguidelines-pro-bounds-pointer-arithmetic)
        // The manager is only partly mapped, so its fields are read by offset.
        /// Index of the active device in `slot_array()`, read from +0x798.
        [[nodiscard]] auto active_device_index() const -> std::uint32_t {
            return *reinterpret_cast<const std::uint32_t *>(reinterpret_cast<const char *>(this) +
                                                            0x798);
        }

        /// The device slot array, read from the unaligned pointer at +0x79C.
        [[nodiscard]] auto slot_array() const -> const DeviceSlot * {
            return *reinterpret_cast<const DeviceSlot *const *>(
                reinterpret_cast<const char *>(this) + 0x79C);
        }

        /// Slot of the active device. Neither the pointer nor the index is checked.
        [[nodiscard]] auto active_slot() const -> const DeviceSlot & {
            return slot_array()[active_device_index()];
        }
        // NOLINTEND(cppcoreguidelines-pro-type-reinterpret-cast,cppcoreguidelines-pro-bounds-pointer-arithmetic)
    };
#pragma clang diagnostic pop

    /// Intermediate object between `InputContext` and `DeviceManager`.
    struct InputSystemState {
        void          *_field_0;       ///< +0x00
        DeviceManager *device_manager; ///< +0x08
    };
    static_assert(0x08 == offsetof(InputSystemState, device_manager));

    /// Top-level input singleton at `qword_147333CB8`, passed as `rcx` to `get_active_device_type`
    /// (`sub_142331CA0`).
    struct InputContext {
        void                    *vtable; ///< +0x00
        std::array<std::byte, 8> _pad08; ///< +0x08
        InputSystemState        *state;  ///< +0x10
    };
    static_assert(0x10 == offsetof(InputContext, state));

    /// One of the three parallel aspect blocks in `RendererAspectState`.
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
    static_assert(0x04 == offsetof(AspectBlock, ratio_primary));
    static_assert(0x08 == offsetof(AspectBlock, ratio_fallback));
    static_assert(0x0C == offsetof(AspectBlock, tile_count));
    static_assert(0x18 == sizeof(AspectBlock));

    /// Renderer aspect state, three parallel blocks in the renderer object reached through
    /// `qword_147170F78`. Block A is the one `DisplayMode_ComputeViewport` (`sub_141D23260`)
    /// reads; block C is the one the recompute (`sub_141D235C0`) writes. Only the AMD SLS paths
    /// ever populate A and B, so on a single monitor A keeps its 16:9 initialisation and the
    /// viewport is never corrected. Offsets are within the renderer object.
    struct RendererAspectState {
        float                    viewport_width;  ///< +0x914
        float                    viewport_height; ///< +0x918
        float                    offset_x;        ///< +0x91C, pillarbox
        float                    offset_y;        ///< +0x920, letterbox
        std::array<std::byte, 4> _pad924;         ///< +0x924
        AspectBlock              active;          ///< +0x928, block A, read by the consumer
        AspectBlock              sls;             ///< +0x940, block B, AMD SLS only
        AspectBlock              computed;        ///< +0x958, block C, written by the recompute
    };
    static_assert(0x000 == offsetof(RendererAspectState, viewport_width));
    static_assert(0x008 == offsetof(RendererAspectState, offset_x));
    static_assert(0x014 == offsetof(RendererAspectState, active));
    static_assert(0x02C == offsetof(RendererAspectState, sls));
    static_assert(0x044 == offsetof(RendererAspectState, computed));

    /// Byte offset of `RendererAspectState` within the renderer object.
    inline constexpr std::uintptr_t k_renderer_aspect_offset = 0x914;

    /// Per-category language availability, written by `InitLanguageFromFile`
    /// (`sub_141882C70`). There are three static instances:
    /// - Menu: 0x146E150C0 (bitfield at 0x146E150D8)
    /// - Subtitle: 0x146E16130 (bitfield at 0x146E16148)
    /// - Audio: 0x146E16C80 (bitfield at 0x146E16C98)
    struct LanguageCategoryInfo {
        std::array<std::uintptr_t, 3> internal_ptrs;   ///< +0x00
        std::uint32_t                 available_langs; ///< +0x18, one bit per language
        std::uint32_t                 default_lang;    ///< +0x1C, fallback language index
    };
    static_assert(0x18 == offsetof(LanguageCategoryInfo, available_langs));
    static_assert(0x1C == offsetof(LanguageCategoryInfo, default_lang));
    static_assert(0x20 == sizeof(LanguageCategoryInfo));
} // namespace games::ac::syndicate
