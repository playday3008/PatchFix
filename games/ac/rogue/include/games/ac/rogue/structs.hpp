#pragma once

#include <cstddef>
#include <cstdint>

#include <array>

#include <windef.h>
#include <d3d11.h>
#include <dxgi.h>

#include "games/ac/array.hpp"

#include "games/ac/rogue/language.hpp"

namespace games::ac::rogue {
    /// The engine's `SmallArray` as Rogue lays it out: 16 bytes, 8-byte aligned.
    template<typename T>
    using SmallArray = games::ac::SmallArray<T, 8>;
    static_assert(0x00 == offsetof(SmallArray<std::nullptr_t>, data));
    static_assert(0x0A == offsetof(SmallArray<std::nullptr_t>, count));
    static_assert(0x08 == alignof(SmallArray<std::nullptr_t>));
    static_assert(0x10 == sizeof(SmallArray<std::nullptr_t>));

    /// The engine's `BigArray` as Rogue lays it out: 16 bytes, 8-byte aligned.
    template<typename T>
    using BigArray = games::ac::BigArray<T, 8>;
    static_assert(0x00 == offsetof(BigArray<std::nullptr_t>, data));
    static_assert(0x08 == offsetof(BigArray<std::nullptr_t>, count));
    static_assert(0x08 == alignof(BigArray<std::nullptr_t>));
    static_assert(0x10 == sizeof(BigArray<std::nullptr_t>));

    /// Reflected string table owner (`LocalizationManager`, vtable 0x1423646D0), kept in the
    /// global `LOC_MANAGER` points at. Left opaque: only passed back to the game.
    struct LocalizationManager;

    /// String table slot `LocalizationManager::Init` loads and the reload call takes.
    // The reload call takes it as a dword argument.
    // NOLINTNEXTLINE(performance-enum-size)
    enum class LocSlot : std::uint32_t {
        ui           = 0, ///< Loaded with `GetLanguage`.
        subtitles    = 1, ///< Loaded with `GetSubtitlesLanguage`.
        ui_secondary = 2, ///< Loaded with `GetLanguage` as well.
    };

    struct View;
    struct Renderer;

    /// Display and window object, 0xB30 bytes (allocated in `sub_1406F4780`, ctor
    /// `sub_1406F4140` over the base `sub_1405C2290`). Not reflected, so the engine has no name
    /// for it. The viewport fit and the multi-monitor check read their size from it. Not fully
    /// mapped.
    struct DisplayManager {
        /// Element of `_array030`. Nothing reads one, so its size and type are unknown; the
        /// destructor runs no element destructors over them.
        struct Entry030;

        const void                 *vtable;             ///< +0x000
        std::uint32_t               origin_x;           ///< +0x008
        std::uint32_t               origin_y;           ///< +0x00C
        float                       width;              ///< +0x010
        float                       height;             ///< +0x014
        std::uint8_t                multi_monitor_flag; ///< +0x018
        std::array<std::byte, 0x03> _pad019;
        /// +0x01C. Width of one monitor; 800 from the base ctor, width / 3 when the monitor query
        /// fails.
        std::uint32_t      single_width;
        SmallArray<View *> views; ///< +0x020, added through vtable slot 1
        /// +0x030. The base ctor (`sub_1405C2290`) leaves it empty and the dtor (`sub_1405CDDF0`)
        /// frees its buffer if owned; no virtual of either vtable and no other found code touches
        /// it.
        SmallArray<Entry030>        _array030;
        std::array<std::byte, 0x08> _pad040;
        /// +0x048. Counts added views whose +0xB0 byte is set.
        std::uint32_t                flagged_view_count;
        std::array<std::byte, 0x9B4> _pad04c;
        HWND                         hwnd;     ///< +0xA00, the window, an `HWND`
        Renderer                    *renderer; ///< +0xA08
        std::array<std::byte, 0x120> _padA10;
    };
    static_assert(0x000 == offsetof(DisplayManager, vtable));
    static_assert(0x008 == offsetof(DisplayManager, origin_x));
    static_assert(0x00C == offsetof(DisplayManager, origin_y));
    static_assert(0x010 == offsetof(DisplayManager, width));
    static_assert(0x014 == offsetof(DisplayManager, height));
    static_assert(0x018 == offsetof(DisplayManager, multi_monitor_flag));
    static_assert(0x01C == offsetof(DisplayManager, single_width));
    static_assert(0x020 == offsetof(DisplayManager, views));
    static_assert(0x030 == offsetof(DisplayManager, _array030));
    static_assert(0x048 == offsetof(DisplayManager, flagged_view_count));
    static_assert(0xA00 == offsetof(DisplayManager, hwnd));
    static_assert(0xA08 == offsetof(DisplayManager, renderer));
    static_assert(0xB30 == sizeof(DisplayManager));

    /// A rendered view, reflected as `View` (record 0x142DED5E0, ctor `sub_1405C6490`), 0x2CC0
    /// bytes and no vtable. The FOV store writes its `fov`; `ComputeViewportFitting`
    /// (`sub_1405A23D0`) reads `fit_mode` and writes `viewport`. Not fully mapped.
    struct View {
        std::array<float, 16>       transform; ///< +0x000, 4x4 matrix, identity from the ctor
        float                       fov;       ///< +0x040, 0.8 from the ctor
        std::array<std::byte, 0x14> _pad044;
        /// +0x058. 1 and 3 fit 4:3, 2 fits 16:9 (the ctor default), 4 skips the fit.
        std::int32_t                fit_mode;
        std::array<std::byte, 0x24> _pad05c;
        /// +0x080. Normalized viewport {x, y, width, height} the fit writes.
        std::array<float, 4>          viewport;
        std::array<std::byte, 0x108>  _pad090;
        DisplayManager               *display; ///< +0x198, set when the view is added
        std::array<std::byte, 0x2B20> _pad1a0;
    };
    static_assert(0x000 == offsetof(View, transform));
    static_assert(0x040 == offsetof(View, fov));
    static_assert(0x058 == offsetof(View, fit_mode));
    static_assert(0x080 == offsetof(View, viewport));
    static_assert(0x198 == offsetof(View, display));
    static_assert(0x2CC0 == sizeof(View));

    /// Two floats, as the 16:9 coordinate fit reads and writes them.
    struct Vec2f {
        float x; ///< +0x00
        float y; ///< +0x04
    };
    static_assert(0x00 == offsetof(Vec2f, x));
    static_assert(0x04 == offsetof(Vec2f, y));
    static_assert(0x08 == sizeof(Vec2f));

    /// Languages available in one category and the one to fall back to: the UI global at
    /// 0x142D07708 and the audio global right after it at 0x142D07710, both written by
    /// `InitLanguageFromFile` (`sub_140018570`). The game loads each as one 8-byte value.
    struct LanguageAvailability {
        LanguageMask available; ///< +0x00
        /// +0x04. `Language` index used when the requested language is not in `available`.
        std::uint32_t fallback;
    };
    static_assert(0x00 == offsetof(LanguageAvailability, available));
    static_assert(0x04 == offsetof(LanguageAvailability, fallback));
    static_assert(0x08 == sizeof(LanguageAvailability));
    static_assert(sizeof(LanguageMask) == sizeof(std::uint32_t), "the game stores masks as dwords");

    /// Frame pacing state read and updated by `UpdateFrameTiming` (0x140821130), allocated with
    /// 0xA0 bytes and built by `sub_140811430`. Not reflected.
    struct FrameTiming {
        std::uint32_t         stability_counter; ///< +0x00
        std::int32_t          current_step;      ///< +0x04
        std::int32_t          num_steps;         ///< +0x08
        std::array<float, 10> step_thresholds;   ///< +0x0C
        std::array<float, 15> avg_samples;       ///< +0x34, ring buffer
        std::uint64_t         target_time;       ///< +0x70, perf counter
        std::uint64_t         current_time;      ///< +0x78, perf counter
        std::uint64_t         previous_time;     ///< +0x80, perf counter
        std::uint64_t         accumulated_ticks; ///< +0x88
        float                 fixed_rate;        ///< +0x90
        std::uint32_t         timing_mode;       ///< +0x94, 0=fixed 1=adaptive 2=vsync 3=averaged
        std::uint8_t          ring_index;        ///< +0x98, wraps at 15
    };
    static_assert(0x00 == offsetof(FrameTiming, stability_counter));
    static_assert(0x04 == offsetof(FrameTiming, current_step));
    static_assert(0x08 == offsetof(FrameTiming, num_steps));
    static_assert(0x0C == offsetof(FrameTiming, step_thresholds));
    static_assert(0x34 == offsetof(FrameTiming, avg_samples));
    static_assert(0x70 == offsetof(FrameTiming, target_time));
    static_assert(0x78 == offsetof(FrameTiming, current_time));
    static_assert(0x80 == offsetof(FrameTiming, previous_time));
    static_assert(0x88 == offsetof(FrameTiming, accumulated_ticks));
    static_assert(0x90 == offsetof(FrameTiming, fixed_rate));
    static_assert(0x94 == offsetof(FrameTiming, timing_mode));
    static_assert(0x98 == offsetof(FrameTiming, ring_index));
    static_assert(0xA0 == sizeof(FrameTiming));

    /// Engine game state, reflected as `WhiteRoomManager` (record 0x142D73B50, vtable
    /// 0x142396180). Global `g_pGameState` at 0x14329ED60; constructor `sub_1402AE1C0`, destructor
    /// `sub_1402A5660`. The `context_ptr_*`, `scene_context`, `world_context`, `session_*`,
    /// `save_ref` and `checkpoint_ref` fields are refcounted engine handles that start at a shared
    /// null handle, not raw pointers.
    struct WhiteRoomManager {
        std::uintptr_t              vtable;          ///< +0x000
        std::array<std::byte, 0x08> pad_008;         ///< +0x008
        std::array<std::byte, 0x10> buffer_1;        ///< +0x010
        std::array<std::byte, 0x10> buffer_2;        ///< +0x020
        std::uintptr_t              context_ptr_1;   ///< +0x030
        std::uintptr_t              context_ptr_2;   ///< +0x038
        std::uintptr_t              context_ptr_3;   ///< +0x040
        std::uintptr_t              context_ptr_4;   ///< +0x048
        std::array<std::byte, 0xF0> list_nodes;      ///< +0x050, six self-linked 0x28-byte nodes
        std::array<std::byte, 0x08> link_data;       ///< +0x140
        std::uintptr_t              node_vtable;     ///< +0x148
        std::uintptr_t              self_ptr;        ///< +0x150
        std::uintptr_t              callback_ptr;    ///< +0x158
        std::array<std::byte, 0x20> scheduler;       ///< +0x160
        std::uintptr_t              iface_vtable_1;  ///< +0x180
        std::array<std::byte, 0x10> iface_data_1;    ///< +0x188
        std::uintptr_t              iface_vtable_2;  ///< +0x198
        std::array<std::byte, 0x10> iface_data_2;    ///< +0x1A0
        std::array<std::byte, 0xB0> event_system;    ///< +0x1B0, embedded reflected `Statechart`
        std::uintptr_t              scene_context;   ///< +0x260
        std::array<std::byte, 0x20> pad_268;         ///< +0x268
        std::uint8_t                is_ready;        ///< +0x288
        std::uint8_t                is_initialized;  ///< +0x289
        std::uint8_t                pad_28a;         ///< +0x28A
        std::uint8_t                update_flag;     ///< +0x28B
        std::array<std::byte, 0x04> pad_28c;         ///< +0x28C
        std::uintptr_t              world_context;   ///< +0x290
        std::uintptr_t              session_ref;     ///< +0x298
        std::uintptr_t              session_handler; ///< +0x2A0
        std::int32_t                state_index;     ///< +0x2A8, -1 for none
        std::array<std::byte, 0x04> pad_2ac;         ///< +0x2AC
        std::uintptr_t              pending_session; ///< +0x2B0
        std::uint8_t                transition_flag; ///< +0x2B8
        std::array<std::byte, 0x03> pad_2b9;         ///< +0x2B9
        std::uint32_t               load_state;      ///< +0x2BC
        std::uint8_t                pause_flag;      ///< +0x2C0
        std::array<std::byte, 0x03> pad_2c1;         ///< +0x2C1
        std::uint32_t               pause_mode;      ///< +0x2C4
        std::uint8_t                cleanup_flag;    ///< +0x2C8
        std::array<std::byte, 0x07> pad_2c9;         ///< +0x2C9
        std::uintptr_t              save_ref;        ///< +0x2D0
        std::uintptr_t              checkpoint_ref;  ///< +0x2D8
    };
    static_assert(0x000 == offsetof(WhiteRoomManager, vtable));
    static_assert(0x010 == offsetof(WhiteRoomManager, buffer_1));
    static_assert(0x020 == offsetof(WhiteRoomManager, buffer_2));
    static_assert(0x030 == offsetof(WhiteRoomManager, context_ptr_1));
    static_assert(0x038 == offsetof(WhiteRoomManager, context_ptr_2));
    static_assert(0x040 == offsetof(WhiteRoomManager, context_ptr_3));
    static_assert(0x048 == offsetof(WhiteRoomManager, context_ptr_4));
    static_assert(0x050 == offsetof(WhiteRoomManager, list_nodes));
    static_assert(0x140 == offsetof(WhiteRoomManager, link_data));
    static_assert(0x148 == offsetof(WhiteRoomManager, node_vtable));
    static_assert(0x150 == offsetof(WhiteRoomManager, self_ptr));
    static_assert(0x158 == offsetof(WhiteRoomManager, callback_ptr));
    static_assert(0x160 == offsetof(WhiteRoomManager, scheduler));
    static_assert(0x180 == offsetof(WhiteRoomManager, iface_vtable_1));
    static_assert(0x188 == offsetof(WhiteRoomManager, iface_data_1));
    static_assert(0x198 == offsetof(WhiteRoomManager, iface_vtable_2));
    static_assert(0x1A0 == offsetof(WhiteRoomManager, iface_data_2));
    static_assert(0x1B0 == offsetof(WhiteRoomManager, event_system));
    static_assert(0x260 == offsetof(WhiteRoomManager, scene_context));
    static_assert(0x288 == offsetof(WhiteRoomManager, is_ready));
    static_assert(0x289 == offsetof(WhiteRoomManager, is_initialized));
    static_assert(0x28B == offsetof(WhiteRoomManager, update_flag));
    static_assert(0x290 == offsetof(WhiteRoomManager, world_context));
    static_assert(0x298 == offsetof(WhiteRoomManager, session_ref));
    static_assert(0x2A0 == offsetof(WhiteRoomManager, session_handler));
    static_assert(0x2A8 == offsetof(WhiteRoomManager, state_index));
    static_assert(0x2B0 == offsetof(WhiteRoomManager, pending_session));
    static_assert(0x2B8 == offsetof(WhiteRoomManager, transition_flag));
    static_assert(0x2BC == offsetof(WhiteRoomManager, load_state));
    static_assert(0x2C0 == offsetof(WhiteRoomManager, pause_flag));
    static_assert(0x2C4 == offsetof(WhiteRoomManager, pause_mode));
    static_assert(0x2C8 == offsetof(WhiteRoomManager, cleanup_flag));
    static_assert(0x2D0 == offsetof(WhiteRoomManager, save_ref));
    static_assert(0x2D8 == offsetof(WhiteRoomManager, checkpoint_ref));
    static_assert(0x2E0 == sizeof(WhiteRoomManager));

    /// Swapchain owner, 0x1B8 bytes, allocated and built (`sub_1406F3DD0`) by the
    /// `DisplayManager` ctor. Holds the output and the display mode list that `sub_1406F0880`
    /// fills and `sub_1406D8C20` indexes. Not reflected. Not fully mapped.
    struct Renderer {
        std::array<std::byte, 0x10>  _pad000;
        IDXGISwapChain              *swap_chain; ///< +0x010
        IDXGIOutput                 *output;     ///< +0x018, first output, set by the ctor
        IDXGIFactory1               *factory;    ///< +0x020, from the adapter's GetParent
        std::array<std::byte, 0x08>  _pad028;
        ID3D11Texture2D             *back_buffer; ///< +0x030, from GetBuffer(0)
        std::array<std::byte, 0x108> _pad038;
        /// +0x140. Passed to CreateSwapChain; the mode list is enumerated for its
        /// `BufferDesc.Format` (+0x150).
        DXGI_SWAP_CHAIN_DESC        swap_chain_desc;
        std::array<std::byte, 0x10> _pad188;
        std::uint8_t                fullscreen; ///< +0x198, passed to SetFullscreenState
        std::array<std::byte, 0x0F> _pad199;
        SmallArray<DXGI_MODE_DESC>  modes; ///< +0x1A8
    };
    static_assert(0x010 == offsetof(Renderer, swap_chain));
    static_assert(0x018 == offsetof(Renderer, output));
    static_assert(0x020 == offsetof(Renderer, factory));
    static_assert(0x030 == offsetof(Renderer, back_buffer));
    static_assert(0x140 == offsetof(Renderer, swap_chain_desc));
    static_assert(0x150 == offsetof(Renderer, swap_chain_desc) +
                               offsetof(DXGI_SWAP_CHAIN_DESC, BufferDesc) +
                               offsetof(DXGI_MODE_DESC, Format));
    static_assert(0x198 == offsetof(Renderer, fullscreen));
    static_assert(0x1A8 == offsetof(Renderer, modes));
    static_assert(0x1B8 == sizeof(Renderer));

    /// Entry of a sequence track binding's target array (`sub_140390A00`).
    struct TrackBindingEntry {
        std::array<std::byte, 0x28> _pad00;
        /// +0x28. Object whose property the track drives, of any reflected type.
        const void                 *target;
        std::array<std::byte, 0x08> _pad30;
    };
    static_assert(0x28 == offsetof(TrackBindingEntry, target));
    static_assert(0x38 == sizeof(TrackBindingEntry));

    /// Sequence track binding at the weight dispatcher (`sub_140390A00`, rbx), 0x120 bytes: its
    /// caller (`sub_140151FE0`) walks an array of them with that stride. Not fully mapped.
    struct TrackBinding {
        std::array<std::byte, 0x08> _pad000;
        const std::uint32_t        *descriptor; ///< +0x008, low three bits select the blend
        std::array<std::byte, 0xF8> _pad010;
        /// +0x108. Only the pointer and `count` (a word at +0x112) are seen read; the capacity
        /// half is assumed from the engine's array layout.
        SmallArray<const TrackBindingEntry> entries;
        std::array<std::byte, 0x08>         _pad118;
    };
    static_assert(0x008 == offsetof(TrackBinding, descriptor));
    static_assert(0x108 == offsetof(TrackBinding, entries));
    static_assert(0x120 == sizeof(TrackBinding));

    /// Camera effect state, reflected as `CameraFXInterface` (record 0x142D8F1D0, vtable
    /// 0x1423A3D70, ctor `sub_140346910`), 0x58 bytes. The camera FX apply (`sub_14033FC40`) adds
    /// `position_offset` to the camera position when `enabled` is set. Its reflected properties
    /// are floats from +0x10 to +0x4C and bytes at +0x50 to +0x52. Not fully mapped.
    struct CameraFXInterface {
        const void                 *vtable; ///< +0x00
        std::array<std::byte, 0x08> _pad08;
        std::array<float, 3>        position_offset; ///< +0x10
        std::array<std::byte, 0x34> _pad1c;
        std::uint8_t                enabled; ///< +0x50, 0 skips the whole FX apply
        std::array<std::byte, 0x07> _pad51;
    };
    static_assert(0x00 == offsetof(CameraFXInterface, vtable));
    static_assert(0x10 == offsetof(CameraFXInterface, position_offset));
    static_assert(0x50 == offsetof(CameraFXInterface, enabled));
    static_assert(0x58 == sizeof(CameraFXInterface));

    /// Camera proxy, reflected as `CameraProxy` (record 0x142D910C0, vtable 0x1423A55F0, ctor
    /// `sub_140361760`), 0x88 bytes, embedded in its owner; the ctor publishes it to the global
    /// that `camera_proxy_load` reads. Not fully mapped.
    struct CameraProxy {
        const void                 *vtable; ///< +0x00
        std::array<std::byte, 0x30> _pad08;
        /// +0x38. Created by the ctor through the reflection factory.
        CameraFXInterface          *camera_fx;
        std::array<std::byte, 0x48> _pad40;
    };
    static_assert(0x00 == offsetof(CameraProxy, vtable));
    static_assert(0x38 == offsetof(CameraProxy, camera_fx));
    static_assert(0x88 == sizeof(CameraProxy));
} // namespace games::ac::rogue
