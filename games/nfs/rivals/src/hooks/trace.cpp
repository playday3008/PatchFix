#include "games/nfs/rivals/hooks/trace.hpp"

#include <cstdint>

#include <atomic>
#include <chrono>
#include <string_view>
#include <utility>

#include <Windows.h>

#include "core/logger.hpp"

#include "core/mem/hook.hpp"
#include "core/mem/write.hpp"

#include "games/nfs/rivals/registry.hpp"

namespace games::nfs::rivals {
    namespace {
        /// `UpdateInfo` fields.
        constexpr std::uintptr_t k_update_interpolation_factor = 0x0C;
        constexpr std::uintptr_t k_update_ticks                = 0x10;
        /// `ClientRaceVehicleComponent::m_raceVehicleTransformCache`, translation row.
        constexpr std::uintptr_t k_rvc_transform_cache_translation = 0x1390;
        /// `SoundPauseEntity` event id and pause count.
        constexpr std::uintptr_t k_event_id          = 0x08;
        constexpr std::uintptr_t k_sound_pause_count = 0x30;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        mem::MidHook g_vehicle_hook;
        mem::MidHook g_sound_pause_hook;
        mem::MidHook g_screen_effect_hook;
#pragma clang diagnostic pop

        auto now_ms() -> std::int64_t {
            return std::chrono::duration_cast<std::chrono::milliseconds>(
                       std::chrono::steady_clock::now().time_since_epoch())
                .count();
        }

        // True at most once per `period_ms` across all threads sharing `last`.
        auto due(std::atomic<std::int64_t> &last, std::int64_t period_ms) -> bool {
            const auto now  = now_ms();
            auto       prev = last.load(std::memory_order_relaxed);
            return now - prev >= period_ms &&
                   last.compare_exchange_strong(prev, now, std::memory_order_relaxed);
        }

        auto tracing() -> bool {
            auto &reg = registry();
            return reg.enabled<TraceHook>() && reg.config<TraceHook>().trace.get();
        }

        // Logs the main update's thread once it is known, so the other lines' thread ids can
        // be compared with it.
        void log_main_thread_once() {
            static std::atomic<bool> logged {false};
            const auto               tid = main_thread_id();
            if (tid != 0 && !logged.exchange(true)) {
                logger::get()->info("[Trace] main update thread {}", tid);
            }
        }

        struct Vec3 {
            float x, y, z;
        };

        auto read_vec3(std::uintptr_t addr) -> Vec3 {
            return {
                .x = mem::read<float>(addr),
                .y = mem::read<float>(addr + 4),
                .z = mem::read<float>(addr + 8),
            };
        }

        // Translation of a component's transform in its ComponentCollection, as the driver
        // component's runtime-parameter update reads it.
        auto collection_translation(std::uintptr_t component) -> Vec3 {
            const auto coll = mem::read<std::uintptr_t>(component + 0x08);
            const auto idx  = mem::read<std::uint8_t>(component + 0x18);
            const auto f    = static_cast<std::uint8_t>(
                mem::read<std::uint32_t>(coll + (16 * std::uintptr_t {idx}) + 20) >> 18U);
            const auto base  = std::uintptr_t {mem::read<std::uint8_t>(coll + 9)};
            const auto group = std::uintptr_t {mem::read<std::uint8_t>(coll + 10)};
            const auto slot  = f == 0xFF ? base + (4 * group) + 1 : base + 5 + (4 * (f + group));
            return read_vec3(coll + (16 * slot) + 0x30);
        }

        std::atomic<std::uintptr_t> g_vehicle {0};
        std::atomic<std::int64_t>   g_vehicle_last {0};
        std::atomic<std::int64_t>   g_vehicle_pick {0};

        // R1 and R3: ClientRaceVehicleComponent::onFrameInterpolationUpdate entry. Follows one
        // component for 5 s at a time, logging up to 10 frames a second.
        struct VehicleFrame {
            [[maybe_unused]] static constexpr std::string_view name = "Trace";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (!tracing()) {
                    return;
                }
                log_main_thread_once();
                const std::uintptr_t component = regs.rcx;
                if (due(g_vehicle_pick, 5000)) {
                    g_vehicle.store(component, std::memory_order_relaxed);
                }
                if (g_vehicle.load(std::memory_order_relaxed) != component ||
                    !due(g_vehicle_last, 100)) {
                    return;
                }
                const std::uintptr_t info = regs.rdx;
                const auto           coll = collection_translation(component);
                const auto cache = read_vec3(component + k_rvc_transform_cache_translation);
                logger::get()->info(
                    "[Trace] vehicle {:#x} t={} tid={} factor={:.3f} ticks={} coll=({:.3f},{:.3f},{:.3f}) "
                    "cache=({:.3f},{:.3f},{:.3f})",
                    component,
                    now_ms(),
                    GetCurrentThreadId(),
                    mem::read<float>(info + k_update_interpolation_factor),
                    mem::read<std::uint32_t>(info + k_update_ticks),
                    coll.x,
                    coll.y,
                    coll.z,
                    cache.x,
                    cache.y,
                    cache.z);
            }
        };

        // R2: SoundPauseEntity::onEvent entry, every call.
        struct SoundPause {
            [[maybe_unused]] static constexpr std::string_view name = "Trace";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (!tracing()) {
                    return;
                }
                log_main_thread_once();
                const std::uintptr_t entity = regs.rcx;
                const std::uintptr_t event  = regs.rdx;
                const auto           main   = last_main();
                logger::get()->info(
                    "[Trace] sound pause entity {:#x} event {:#x} count={} audio_pause_count={} "
                    "main_paused={} tid={}",
                    entity,
                    mem::read<std::uint32_t>(event + k_event_id),
                    mem::read<std::int32_t>(entity + k_sound_pause_count),
                    game_audio_pause_count().value_or(-1),
                    main != 0 ? mem::read<std::uint8_t>(main + k_main_paused) : 0xFF,
                    GetCurrentThreadId());
            }
        };

        std::atomic<std::int64_t> g_screen_effect_last {0};

        // R3: ClientUIScreenEffectEntity updater postQueryUpdate entry, up to 2 lines a second.
        struct ScreenEffectUpdate {
            [[maybe_unused]] static constexpr std::string_view name = "Trace";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (!tracing() || !due(g_screen_effect_last, 500)) {
                    return;
                }
                log_main_thread_once();
                const std::uintptr_t info = regs.rdx;
                logger::get()->info("[Trace] screen effect update tid={} factor={:.3f} ticks={}",
                                    GetCurrentThreadId(),
                                    mem::read<float>(info + k_update_interpolation_factor),
                                    mem::read<std::uint32_t>(info + k_update_ticks));
            }
        };

        template<typename Functor>
        auto install_one(mem::MidHook &slot, std::uintptr_t addr) -> bool {
            auto result = mem::hook::make<Functor>(addr);
            if (!result) {
                logger::get()->error("NFSRivals TraceHook: 0x{:X}: {}", addr, result.error());
                return false;
            }
            slot = std::move(*result);
            return true;
        }
    } // namespace
} // namespace games::nfs::rivals

namespace hooks {
    auto HookTraits<games::nfs::rivals::TraceHook>::install(const Addrs &addrs) -> bool {
        namespace nr = games::nfs::rivals;
        nr::resolve_audio_manager(addrs.sound_pause_event.value());
        if (!nr::install_one<nr::VehicleFrame>(nr::g_vehicle_hook,
                                               addrs.rvc_frame_interpolation_update.value()) ||
            !nr::install_one<nr::SoundPause>(nr::g_sound_pause_hook,
                                             addrs.sound_pause_event.value()) ||
            !nr::install_one<nr::ScreenEffectUpdate>(
                nr::g_screen_effect_hook,
                addrs.screen_effect_post_query_update.value())) {
            nr::g_vehicle_hook.reset();
            nr::g_sound_pause_hook.reset();
            nr::g_screen_effect_hook.reset();
            return false;
        }
        logger::get()->info("NFSRivals TraceHook: installed ({})",
                            nr::registry().config<nr::TraceHook>().trace.get() ? "tracing"
                                                                               : "idle");
        return true;
    }
} // namespace hooks
