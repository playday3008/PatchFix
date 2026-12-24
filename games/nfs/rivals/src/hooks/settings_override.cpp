#include "games/nfs/rivals/hooks/settings_override.hpp"

#include <cmath>
#include <cstdint>

#include <array>
#include <atomic>
#include <bit>
#include <mutex>
#include <optional>
#include <string_view>
#include <utility>

#include "core/logger.hpp"

#include "core/diagnostics/callback_lock.hpp"
#include "core/mem/hook.hpp"
#include "core/mem/insn.hpp"
#include "core/mem/lifetime.hpp"
#include "core/mem/write.hpp"

#include "games/nfs/rivals/hooks/sim_rate.hpp"
#include "games/nfs/rivals/registry.hpp"
#include "games/nfs/rivals/structs.hpp"

namespace hooks {
    namespace {
        using Tag    = games::nfs::rivals::SettingsOverrideHook;
        using Config = HookTraits<Tag>::Config;
        using diagnostics::CallbackMutex;
        using diagnostics::CallbackScope;
        using diagnostics::release_after_fault;
        using games::nfs::rivals::TrackedSetting;
        namespace fb = games::nfs::rivals::fb;

        /// `SettingsManager::getByType(manager, TypeInfo*)`: the registered settings object of
        /// that type, or 0 before it is registered. Takes the manager's own lock.
        using GetContainer = std::uintptr_t (*)(std::uintptr_t, std::uintptr_t);

        /// Distance from the hooked `mov rcx, rax` to the apply function's merge point, the
        /// `lea rcx, [rsp+60h]` both apply paths reach.
        constexpr std::uintptr_t k_merge_offset = 0x67;
        constexpr auto k_merge_bytes = std::to_array<std::uint8_t>({0x48, 0x8D, 0x4C, 0x24, 0x60});

        // Written once by install(), before either hook can run.
        struct Targets {
            std::uintptr_t client {};
            std::uintptr_t gametime {};
            std::uintptr_t renderdevice {};
            std::uintptr_t ant {}; ///< 0 when its signature was not found.
            std::uintptr_t manager_global {};
            GetContainer   get {};
        } g_targets;

        // The game thread writes these from the post-apply hook and the INI watcher from
        // on_reload/on_disable, so every access holds g_mutex.
        struct Tracked {
            TrackedSetting<bool>         unlock;
            TrackedSetting<float>        frame_cap;
            TrackedSetting<float>        background_cap;
            TrackedSetting<bool>         vsync;
            TrackedSetting<bool>         interpolate_poses;
            TrackedSetting<bool>         single_player_fixed_tick;
            TrackedSetting<std::int32_t> clamp_ticks;
        } g_tracked;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        CallbackMutex<std::mutex> g_mutex;

        mem::MidHook g_capture_hook;
        mem::MidHook g_apply_hook;
        mem::MidHook g_frame_limit_hook;
#pragma clang diagnostic pop

        // The settings object being applied on this thread, set before the reflection applier
        // runs and consumed at the merge point after it.
        struct Pending {
            std::uintptr_t type_info {};
            std::uintptr_t object {};
        };
        thread_local Pending t_pending;

        // `ForceSimRate` of the game's first GameTimeSettings apply, 0 before it. The game reads
        // the launch option once at startup, so the first apply already holds the final rate.
        std::atomic<std::uint32_t> g_sim_rate {0};

        // Whether the simulation should run extra ticks after a slow frame: at a recorded rate
        // other than 30 Hz, while SimRate has its plan, is on and asks for it. The plan check
        // matters during SimRate's own install, where the registry still counts it enabled.
        auto catches_up() -> bool {
            namespace nr   = games::nfs::rivals;
            auto &registry = nr::registry();
            return std::bit_cast<std::uint32_t>(nr::sim_tick_length()) !=
                       std::bit_cast<std::uint32_t>(nr::tick_length(nr::k_default_sim_rate)) &&
                   nr::sim_rate_planned() && registry.enabled<nr::SimRateHook>() &&
                   registry.config<nr::SimRateHook>().catch_up.get();
        }

        // Writes the overrides `cfg` asks for into a settings object of type `type_info`, or puts
        // the game's own values back when `cfg` is null. Objects of other types are left alone.
        // Unlock off also gives the frame caps back to the game: they only matter in the
        // variable frame rate mode.
        void apply(std::uintptr_t type_info, std::uintptr_t object, const Config *const cfg) {
            namespace nr      = games::nfs::rivals;
            const bool unlock = cfg != nullptr && cfg->unlock.get();

            const std::scoped_lock<CallbackMutex<std::mutex>> lock(g_mutex);
            if (type_info == g_targets.client) {
                g_tracked.unlock.apply(
                    mem::start_lifetime_as<fb::ClientSettings>(object)->VisualFrameInterpolation,
                    unlock ? std::optional(true) : std::nullopt);
            } else if (type_info == g_targets.ant && g_targets.ant != 0) {
                g_tracked.interpolate_poses.apply(
                    mem::start_lifetime_as<fb::AntSettings>(object)->InterpolatePoses,
                    unlock ? std::optional(true) : std::nullopt);
            } else if (type_info == g_targets.gametime) {
                auto &settings = *mem::start_lifetime_as<fb::GameTimeSettings>(object);
                g_tracked.frame_cap.apply(
                    settings.MaxVariableFps,
                    unlock ? std::optional(nr::frame_cap_value(cfg->frame_cap.get()))
                           : std::nullopt);
                g_tracked.background_cap.apply(
                    settings.MaxInactiveVariableFps,
                    unlock ? std::optional(nr::frame_cap_value(cfg->background_cap.get()))
                           : std::nullopt);
                const bool catch_up = cfg != nullptr && catches_up();
                // Takes effect only with ForceSinglePlayerFixedTick, which the client sets when a
                // single-player level starts: it then caps a frame's time step at one tick.
                g_tracked.single_player_fixed_tick.apply(settings.EnableSinglePlayerFixedTick,
                                                         catch_up ? std::optional(false)
                                                                  : std::nullopt);
                // ClampTicks: most ticks run in one frame; ticks due beyond it are dropped, so a
                // frame slower than that slows the game. 1 in the shipped data.
                g_tracked.clamp_ticks.apply(
                    settings.ClampTicks,
                    catch_up ? std::optional(nr::catch_up_ticks(g_sim_rate.load())) : std::nullopt);
            } else if (type_info == g_targets.renderdevice) {
                // VSyncEnable is read on every Present.
                g_tracked.vsync.apply(
                    mem::start_lifetime_as<fb::DxDisplaySettings>(object)->VSyncEnable,
                    cfg != nullptr ? nr::vsync_value(cfg->vsync.get()) : std::nullopt);
            }
        }

        // Puts the game's own value back into every tracked field of a settings object of type
        // `type_info`, so what the game's applier leaves there afterwards is what it wrote. Objects
        // of other types are left alone.
        void release(std::uintptr_t type_info, std::uintptr_t object) {
            const std::scoped_lock<CallbackMutex<std::mutex>> lock(g_mutex);
            if (type_info == g_targets.client) {
                g_tracked.unlock.release(
                    mem::start_lifetime_as<fb::ClientSettings>(object)->VisualFrameInterpolation);
            } else if (type_info == g_targets.ant && g_targets.ant != 0) {
                g_tracked.interpolate_poses.release(
                    mem::start_lifetime_as<fb::AntSettings>(object)->InterpolatePoses);
            } else if (type_info == g_targets.gametime) {
                auto &settings = *mem::start_lifetime_as<fb::GameTimeSettings>(object);
                g_tracked.frame_cap.release(settings.MaxVariableFps);
                g_tracked.background_cap.release(settings.MaxInactiveVariableFps);
                g_tracked.single_player_fixed_tick.release(settings.EnableSinglePlayerFixedTick);
                g_tracked.clamp_ticks.release(settings.ClampTicks);
            } else if (type_info == g_targets.renderdevice) {
                g_tracked.vsync.release(
                    mem::start_lifetime_as<fb::DxDisplaySettings>(object)->VSyncEnable);
            }
        }

        // Applies to every override target that is already registered.
        void apply_registered(const Config *const cfg) {
            const auto manager = mem::read<std::uintptr_t>(g_targets.manager_global);
            if (manager == 0) {
                return;
            }
            for (const auto type_info :
                 {g_targets.client, g_targets.gametime, g_targets.renderdevice, g_targets.ant}) {
                if (type_info == 0) {
                    continue;
                }
                if (const auto object = g_targets.get(manager, type_info); object != 0) {
                    apply(type_info, object, cfg);
                }
            }
        }

        /// The engine's window focus test.
        using WindowFocused = bool (*)();

        WindowFocused g_window_focused = nullptr; ///< Set once by install(), before its hook.

        // Frame timer, right after its check that the window is neither minimized nor hidden,
        // result in al. The engine only applies its inactive cap then; while unlocked, an
        // unfocused window counts as inactive too, the same focus the audio mute goes by.
        struct FrameLimitActive {
            [[maybe_unused]] static constexpr std::string_view name = "SettingsOverride";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                auto &registry = games::nfs::rivals::registry();
                if ((regs.rax & 0xFFU) != 0 && registry.enabled<Tag>() &&
                    registry.config<Tag>().unlock.get() && !g_window_focused()) {
                    regs.rax &= ~std::uintptr_t {0xFF};
                }
            }
        };

        // Both apply hooks: each opens its CallbackScope first thing, and after a fault lets go of
        // the lock and of the settings object it was applying.
        struct ApplyCallback {
            [[maybe_unused]] static void on_fault() {
                release_after_fault();
                t_pending = {};
            }
        };

        struct CaptureApply : ApplyCallback {
            [[maybe_unused]] static constexpr std::string_view name = "SettingsOverride";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const CallbackScope scope;
                t_pending = {.type_info = regs.rax, .object = regs.rsi};
                release(regs.rax, regs.rsi);
            }
        };

        struct AfterApply : ApplyCallback {
            [[maybe_unused]] static constexpr std::string_view name = "SettingsOverride";

            [[maybe_unused]] static void operator()(mem::Registers & /*regs*/) {
                const CallbackScope scope;

                const Pending pending = std::exchange(t_pending, {});
                if (pending.object == 0) {
                    return;
                }
                namespace nr = games::nfs::rivals;
                // Recorded before the overrides are applied, so the first apply already catches
                // up at the new rate.
                std::uint32_t rate = 0;
                if (pending.type_info == g_targets.gametime) {
                    rate = mem::start_lifetime_as<const fb::GameTimeSettings>(pending.object)
                               ->ForceSimRate;
                    if (rate == 0) {
                        rate = nr::k_default_sim_rate;
                    }
                    std::uint32_t none = 0;
                    if (g_sim_rate.compare_exchange_strong(none, rate)) {
                        logger::get()->info(
                            "NFSRivals SettingsOverrideHook: simulation runs at {} Hz",
                            static_cast<int>(std::lround(1.0F / nr::tick_length(rate))));
                    }
                }
                auto &registry = nr::registry();
                apply(pending.type_info,
                      pending.object,
                      registry.enabled<Tag>() ? &registry.config<Tag>() : nullptr);
                if (rate != 0) {
                    nr::on_gametime_applied(rate);
                }
            }
        };
    } // namespace
} // namespace hooks

namespace games::nfs::rivals {
    auto sim_tick_length() -> float {
        return tick_length(hooks::g_sim_rate.load(std::memory_order_relaxed));
    }

    void reapply_settings() {
        auto &reg = registry();
        hooks::apply_registered(
            reg.enabled<SettingsOverrideHook>() ? &reg.config<SettingsOverrideHook>() : nullptr);
    }
} // namespace games::nfs::rivals

namespace hooks {
    auto HookTraits<Tag>::install(const Addrs &addrs) -> bool {
        const auto client       = addrs.client_settings_ref.value();
        const auto gametime     = addrs.gametime_settings_ref.value();
        const auto renderdevice = addrs.renderdevice_settings_ref.value();

        // lea rdx, TypeInfo (+0); mov rcx, [manager] (+7); call getter (+14)
        g_targets.client         = mem::insn::read_rel(client + 3);
        g_targets.gametime       = mem::insn::read_rel(gametime + 3);
        g_targets.manager_global = mem::insn::read_rel(client + 10);
        g_targets.get            = reinterpret_cast<GetContainer>(mem::insn::read_rel(client + 15));
        // mov rcx, [manager] (+0); lea rdx, TypeInfo (+7)
        g_targets.renderdevice = mem::insn::read_rel(renderdevice + 10);
        if (addrs.ant_settings_ref) {
            g_targets.ant = mem::insn::read_rel(*addrs.ant_settings_ref + 3);
        } else {
            logger::get()->warn("NFSRivals SettingsOverrideHook: AntSettings not found, animation "
                                "pose interpolation left to the game");
        }

        const auto capture = addrs.settings_apply_typed.value();
        const auto merge   = capture + k_merge_offset;
        if (mem::read<std::array<std::uint8_t, 5>>(merge) != k_merge_bytes) {
            logger::get()->error(
                "NFSRivals SettingsOverrideHook: unexpected bytes at merge point 0x{:X}",
                merge);
            return false;
        }

        auto apply_hook = mem::hook::make<AfterApply>(merge);
        if (!apply_hook) {
            logger::get()->error("NFSRivals SettingsOverrideHook: {}", apply_hook.error());
            return false;
        }
        auto capture_hook = mem::hook::make<CaptureApply>(capture);
        if (!capture_hook) {
            logger::get()->error("NFSRivals SettingsOverrideHook: {}", capture_hook.error());
            return false;
        }
        g_apply_hook   = std::move(*apply_hook);
        g_capture_hook = std::move(*capture_hook);

        if (addrs.frame_limit_active && addrs.window_focused) {
            g_window_focused = reinterpret_cast<WindowFocused>(*addrs.window_focused);
            if (auto limit = mem::hook::make<FrameLimitActive>(*addrs.frame_limit_active)) {
                g_frame_limit_hook = std::move(*limit);
            } else {
                logger::get()->warn("NFSRivals SettingsOverrideHook: {}", limit.error());
            }
        } else {
            logger::get()->warn("NFSRivals SettingsOverrideHook: frame limiter not found, "
                                "BackgroundFrameCap only applies while minimized");
        }

        apply_registered(&games::nfs::rivals::registry().config<Tag>());

        logger::get()->info("NFSRivals SettingsOverrideHook: installed at 0x{:X} and 0x{:X} "
                            "(Client 0x{:X}, GameTime 0x{:X}, RenderDevice 0x{:X}, Ant 0x{:X})",
                            capture,
                            merge,
                            g_targets.client,
                            g_targets.gametime,
                            g_targets.renderdevice,
                            g_targets.ant);
        return true;
    }

    void HookTraits<Tag>::on_reload(const Config &cfg) {
        apply_registered(&cfg);
    }

    void HookTraits<Tag>::on_disable() {
        apply_registered(nullptr);
    }
} // namespace hooks
