#include "games/nfs/rivals/hooks/map_cursor.hpp"

#include <cstddef>
#include <cstdint>

#include <array>
#include <string_view>
#include <utility>

#include "core/logger.hpp"

#include "core/mem/hook.hpp"
#include "core/mem/lifetime.hpp"

#include "games/nfs/rivals/registry.hpp"
#include "games/nfs/rivals/structs.hpp"

namespace games::nfs::rivals {
    namespace {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        std::array<mem::MidHook, 4> g_hooks;
#pragma clang diagnostic pop

        auto active() -> bool {
            auto &reg = registry();
            return reg.enabled<MapCursorHook>() && reg.enabled<SettingsOverrideHook>() &&
                   reg.config<SettingsOverrideHook>().unlock.get();
        }

        // In the map widget update, the UI frame time is in xmm10 and the widget's data in rsi
        // throughout. Frames' worth of time that passed, 1 at 30 FPS.
        auto frames(const mem::Registers &regs) -> float {
            return regs.xmm10.f32[0] / k_map_frame_time;
        }

        // Share of the cursor velocity lost per frame.
        auto friction(const mem::Registers &regs) -> float {
            return mem::start_lifetime_as<const fb::UISubMenuMapWidgetEntityData>(regs.rsi)
                ->FrictionalForce;
        }

        // Before the cursor velocity is scaled by xmm7 = 1 - FrictionalForce.
        struct CursorDecay {
            [[maybe_unused]] static constexpr std::string_view name = "MapCursor";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (active()) {
                    regs.xmm7.f32[0] = frames_retained(friction(regs), frames(regs));
                }
            }
        };

        // Before the input velocity in xmm2 is scaled by the widget's gain and added.
        struct CursorImpulse {
            [[maybe_unused]] static constexpr std::string_view name = "MapCursor";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (!active()) {
                    return;
                }
                const float gain = frames_impulse_gain(friction(regs), frames(regs));
                for (auto &lane : regs.xmm2.f32) {
                    lane *= gain;
                }
            }
        };

        // Before xmm1 = velocity * frame time is multiplied by the frame time in xmm0 again and
        // added to the cursor position.
        struct CursorMove {
            [[maybe_unused]] static constexpr std::string_view name = "MapCursor";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (!active()) {
                    return;
                }
                for (auto &lane : regs.xmm0.f32) {
                    lane = k_map_frame_time;
                }
            }
        };

        // In the map zoom update, frame time in xmm1 and copied to xmm2, before xmm2 is multiplied
        // by the zoom rate and the frame time again and added to the zoom.
        struct ZoomStep {
            [[maybe_unused]] static constexpr std::string_view name = "MapCursor";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (active()) {
                    regs.xmm2.f32[0] = k_map_frame_time;
                }
            }
        };

        template<typename Functor>
        auto install_one(std::size_t slot, std::uintptr_t addr) -> bool {
            auto result = mem::hook::make<Functor>(addr);
            if (!result) {
                logger::get()->error("NFSRivals MapCursorHook: 0x{:X}: {}", addr, result.error());
                return false;
            }
            g_hooks.at(slot) = std::move(*result);
            return true;
        }
    } // namespace
} // namespace games::nfs::rivals

namespace hooks {
    auto HookTraits<games::nfs::rivals::MapCursorHook>::install(const Addrs &addrs) -> bool {
        namespace nr = games::nfs::rivals;
        if (!nr::install_one<nr::CursorDecay>(0, addrs.map_cursor_decay.value()) ||
            !nr::install_one<nr::CursorImpulse>(1, addrs.map_cursor_impulse.value()) ||
            !nr::install_one<nr::CursorMove>(2, addrs.map_cursor_move.value()) ||
            !nr::install_one<nr::ZoomStep>(3, addrs.map_zoom_step.value())) {
            for (auto &hook : nr::g_hooks) {
                hook.reset();
            }
            return false;
        }
        logger::get()->info(
            "NFSRivals MapCursorHook: installed at 0x{:X}, 0x{:X}, 0x{:X} and 0x{:X}",
            addrs.map_cursor_decay.value(),
            addrs.map_cursor_impulse.value(),
            addrs.map_cursor_move.value(),
            addrs.map_zoom_step.value());
        return true;
    }
} // namespace hooks
