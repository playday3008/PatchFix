#include "games/ac/rogue/hooks/mouse_smoothing.hpp"

#include <cstddef>
#include <cstdint>

#include <atomic>
#include <string_view>
#include <utility>

#include "core/logger.hpp"

#include "core/mem/hook.hpp"

#include "games/ac/rogue/registry.hpp"

namespace hooks {
    namespace {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        mem::MidHook g_mouse_hook;
#pragma clang diagnostic pop

        using Tag = games::ac::rogue::MouseSmoothingHook;

        // The DIMOUSESTATE buffer inside the DirectInput manager: lX and lY of the
        // delta the input update is about to hand to the event consumers. The copy
        // at +0x2216C is made after they run, so patching that one changes nothing.
        constexpr std::ptrdiff_t k_delta_x_offset = 0x22180;
        constexpr std::ptrdiff_t k_delta_y_offset = 0x22184;

        games::ac::rogue::MouseAxisFilter g_axis_x;
        games::ac::rogue::MouseAxisFilter g_axis_y;

        auto factor_active(float factor) -> bool {
            return factor >= games::ac::rogue::k_mouse_min_factor && factor < 1.0F;
        }

        struct MouseSmoothingFunctor {
            [[maybe_unused]] static constexpr std::string_view name = "MouseSmoothing";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                auto *delta_x = reinterpret_cast<std::int32_t *>(regs.rdi + k_delta_x_offset);
                auto *delta_y = reinterpret_cast<std::int32_t *>(regs.rdi + k_delta_y_offset);

                const auto  raw_x  = static_cast<float>(*delta_x);
                const auto  raw_y  = static_cast<float>(*delta_y);
                const float factor = games::ac::rogue::registry().config<Tag>().factor.get();

                // Menus drive the hardware cursor from this same buffer, so the
                // compensation must only run while the player is actually in game.
                if (!games::ac::rogue::registry().enabled<Tag>() || !factor_active(factor) ||
                    !is_in_game().load(std::memory_order_relaxed)) {
                    g_axis_x.reset(raw_x);
                    g_axis_y.reset(raw_y);
                    return;
                }

                *delta_x = g_axis_x.apply(raw_x, factor);
                *delta_y = g_axis_y.apply(raw_y, factor);
            }
        };
    } // namespace

    void HookTraits<Tag>::on_reload(const Config &cfg) {
        const float factor = cfg.factor.get();
        if (factor < games::ac::rogue::k_mouse_min_factor) {
            logger::get()->warn("MouseSmoothing: SmoothingFactor {} is below the {} floor, "
                                "compensation off",
                                factor,
                                games::ac::rogue::k_mouse_min_factor);
        } else if (factor >= 1.0F) {
            logger::get()->info("MouseSmoothing: SmoothingFactor 1.0, compensation off");
        } else {
            logger::get()->trace("MouseSmoothing: SmoothingFactor {}", factor);
        }
    }

    auto HookTraits<Tag>::install(const Addrs &addrs) -> bool {
        auto addr = addrs.mouse_state_update.value();
        logger::get()->trace("MouseSmoothingHook: installing at 0x{:X}", addr);

        if (auto h = mem::hook::make<MouseSmoothingFunctor>(addr)) {
            g_mouse_hook = std::move(*h);
        } else {
            logger::get()->error("MouseSmoothingHook: hook failed: {}", h.error());
            return false;
        }

        on_reload(games::ac::rogue::registry().config<Tag>());

        logger::get()->info("MouseSmoothingHook: installed");
        return true;
    }
} // namespace hooks
