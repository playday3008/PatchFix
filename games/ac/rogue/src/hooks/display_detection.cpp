#include "games/ac/rogue/hooks/display_detection.hpp"

#include <cstdint>

#include <atomic>
#include <compare>
#include <string_view>
#include <utility>

#include "core/logger.hpp"

#include "core/mem/hook.hpp"

#include "games/ac/rogue/game_data.hpp"
#include "games/ac/rogue/registry.hpp"
#include "games/ac/rogue/structs.hpp"

namespace hooks {
    using games::ac::rogue::MultiMonitor;

    namespace {
        using Data = games::game_data<games::ac::Rogue>;
        using Tag  = games::ac::rogue::DisplayDetectionHook;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        std::atomic<float> g_cached_width {0.0F};
        std::atomic<float> g_cached_height {0.0F};
        mem::MidHook       g_display_hook;
#pragma clang diagnostic pop

        struct DisplayFlagHook {
            [[maybe_unused]] static constexpr std::string_view name = "DisplayDetection";

            /// Replays the erased `comiss xmm1, xmm0; jae +2; mov edx, esi`.
            ///
            /// Unordered (NaN) compares leave CF set, so the `mov` runs for them too.
            [[maybe_unused]] static void replay(mem::Registers &regs) {
                constexpr std::uintptr_t k_cf = 1U << 0U;
                constexpr std::uintptr_t k_pf = 1U << 2U;
                constexpr std::uintptr_t k_af = 1U << 4U;
                constexpr std::uintptr_t k_zf = 1U << 6U;
                constexpr std::uintptr_t k_sf = 1U << 7U;
                constexpr std::uintptr_t k_of = 1U << 11U;

                const float    a     = regs.xmm1.f32[0];
                const float    b     = regs.xmm0.f32[0];
                std::uintptr_t flags = regs.rflags & ~(k_cf | k_pf | k_af | k_zf | k_sf | k_of);
                const auto     order = a <=> b;
                if (order == std::partial_ordering::unordered) {
                    flags |= k_zf | k_pf | k_cf;
                } else if (order < 0) {
                    flags |= k_cf;
                } else if (order == 0) {
                    flags |= k_zf;
                }
                regs.rflags = flags;

                if ((flags & k_cf) != 0) {
                    regs.rdx = static_cast<std::uint32_t>(regs.rsi);
                }
            }

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const auto *display =
                    reinterpret_cast<const games::ac::rogue::DisplaySettings *>(regs.rbx);
                g_cached_width.store(display->width, std::memory_order_relaxed);
                g_cached_height.store(display->height, std::memory_order_relaxed);

                if (!games::ac::rogue::registry().enabled<Tag>()) {
                    replay(regs);
                    return;
                }

                auto mode = games::ac::rogue::registry().config<Tag>().multi_monitor.get();
                switch (mode) {
                    case MultiMonitor::ForceSingle:
                        regs.rdx = 0;
                        break;
                    case MultiMonitor::ForceMulti:
                        regs.rdx = 1;
                        break;
                    case MultiMonitor::Auto: {
                        const float w = display->width;
                        const float h = display->height;
                        regs.rdx = (h > 0.0F && (w / h) >= Data::k_triple_screen_threshold) ? 1 : 0;
                        break;
                    }
                    case MultiMonitor::_count:
                    default:
                        std::unreachable();
                }
            }
        };
    } // namespace

    void HookTraits<games::ac::rogue::DisplayDetectionHook>::on_reload(const Config &cfg) {
        const float w = g_cached_width.load(std::memory_order_relaxed);
        const float h = g_cached_height.load(std::memory_order_relaxed);
        if (w == 0.0F && h == 0.0F) {
            return;
        }

        logger::get()->info(
            "DisplayDetection: reload mode={}, w={}, h={} — flag written by callback each frame",
            std::to_underlying(cfg.multi_monitor.get()),
            w,
            h);
    }

    auto HookTraits<games::ac::rogue::DisplayDetectionHook>::install(const Addrs &addrs) -> bool {
        logger::get()->trace("DisplayDetectionHook: installing at 0x{:X}",
                             addrs.display_flag.value());
        auto addr = addrs.display_flag.value();
        if (auto h = mem::hook::make<DisplayFlagHook>(addr, addr + 7)) {
            g_display_hook = std::move(*h);
        } else {
            logger::get()->error("DisplayDetectionHook: hook failed: {}", h.error());
            return false;
        }
        logger::get()->trace("DisplayDetectionHook: installed");
        return true;
    }
} // namespace hooks
