#include "games/nfs/rivals/hooks/settings_override.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>

#include <array>
#include <atomic>
#include <mutex>
#include <optional>
#include <string_view>
#include <utility>

#include "core/logger.hpp"

#include "core/mem/hook.hpp"
#include "core/mem/insn.hpp"
#include "core/mem/write.hpp"

#include "games/nfs/rivals/registry.hpp"

namespace hooks {
    namespace {
        using Tag    = games::nfs::rivals::SettingsOverrideHook;
        using Config = HookTraits<Tag>::Config;
        using games::nfs::rivals::TrackedSetting;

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
            TrackedSetting<bool>  unlock;
            TrackedSetting<float> frame_cap;
            TrackedSetting<float> background_cap;
            TrackedSetting<bool>  vsync;
            TrackedSetting<bool>  interpolate_poses;
        } g_tracked;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        std::mutex   g_mutex;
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

        std::atomic<float> g_sim_tick {0.0F}; ///< Tick length, once read from the game.

        template<typename T>
        auto field(std::uintptr_t object, std::size_t offset) -> T & {
            return mem::span_at<T>(object + offset, 1).front();
        }

        // Writes the overrides `cfg` asks for into a settings object of type `type_info`, or puts
        // the game's own values back when `cfg` is null. Objects of other types are left alone.
        // Unlock off also gives the frame caps back to the game: they only matter in the
        // variable frame rate mode.
        void apply(std::uintptr_t type_info, std::uintptr_t object, const Config *const cfg) {
            namespace nr      = games::nfs::rivals;
            const bool unlock = cfg != nullptr && cfg->unlock.get();

            const std::scoped_lock<std::mutex> lock(g_mutex);
            if (type_info == g_targets.client) {
                g_tracked.unlock.apply(field<bool>(object, nr::k_client_visual_frame_interpolation),
                                       unlock ? std::optional(true) : std::nullopt);
            } else if (type_info == g_targets.ant && g_targets.ant != 0) {
                g_tracked.interpolate_poses.apply(field<bool>(object, nr::k_ant_interpolate_poses),
                                                  unlock ? std::optional(true) : std::nullopt);
            } else if (type_info == g_targets.gametime) {
                g_tracked.frame_cap.apply(
                    field<float>(object, nr::k_gametime_max_variable_fps),
                    unlock ? std::optional(nr::frame_cap_value(cfg->frame_cap.get()))
                           : std::nullopt);
                g_tracked.background_cap.apply(
                    field<float>(object, nr::k_gametime_max_inactive_variable_fps),
                    unlock ? std::optional(nr::frame_cap_value(cfg->background_cap.get()))
                           : std::nullopt);
            } else if (type_info == g_targets.renderdevice) {
                g_tracked.vsync.apply(field<bool>(object, nr::k_renderdevice_vsync_enable),
                                      cfg != nullptr ? nr::vsync_value(cfg->vsync.get())
                                                     : std::nullopt);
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

        struct CaptureApply {
            [[maybe_unused]] static constexpr std::string_view name = "SettingsOverride";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                t_pending = {.type_info = regs.rax, .object = regs.rsi};
            }
        };

        struct AfterApply {
            [[maybe_unused]] static constexpr std::string_view name = "SettingsOverride";

            [[maybe_unused]] static void operator()(mem::Registers & /*regs*/) {
                const Pending pending = std::exchange(t_pending, {});
                if (pending.object == 0) {
                    return;
                }
                auto &registry = games::nfs::rivals::registry();
                apply(pending.type_info,
                      pending.object,
                      registry.enabled<Tag>() ? &registry.config<Tag>() : nullptr);
            }
        };
    } // namespace
} // namespace hooks

namespace games::nfs::rivals {
    auto sim_tick_length() -> float {
        using hooks::g_sim_tick;
        using hooks::g_targets;
        if (const float tick = g_sim_tick.load(std::memory_order_relaxed); tick > 0.0F) {
            return tick;
        }
        const auto manager = mem::read<std::uintptr_t>(g_targets.manager_global);
        const auto object  = manager != 0 ? g_targets.get(manager, g_targets.gametime)
                                          : std::uintptr_t {0};
        if (object == 0) {
            return tick_length(k_default_sim_rate);
        }
        const auto  rate = mem::read<std::uint32_t>(object + k_gametime_force_sim_rate);
        const float tick = tick_length(rate);
        if (g_sim_tick.exchange(tick, std::memory_order_relaxed) == 0.0F) {
            logger::get()->info("NFSRivals SettingsOverrideHook: simulation runs at {} Hz",
                                static_cast<int>(std::lround(1.0F / tick)));
        }
        return tick;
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
