#include "games/nfs/rivals/hooks/pause.hpp"

#include <cstddef>
#include <cstdint>

#include <atomic>
#include <chrono>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <Windows.h>

#include "core/logger.hpp"

#include "core/mem/hook.hpp"
#include "core/mem/insn.hpp"
#include "core/mem/write.hpp"

#include "games/nfs/rivals/registry.hpp"

namespace games::nfs::rivals {
    namespace {
        // Set by resolve_menu_root() at install.
        std::atomic<std::uintptr_t> g_menu_root_global {0};

        std::atomic<std::uintptr_t> g_main {0};
        std::atomic<std::uint32_t>  g_main_thread {0};
        std::atomic<std::uint64_t>  g_main_frames {0};

        // Written by the main update and read by the server update, which runs on a job thread
        // when the server is asynchronous, and by the client physics update.
        std::atomic<bool> g_freeze {false};
        // Client physics updates skipped since the freeze started, for the trace.
        std::atomic<std::uint64_t> g_physics_skipped {0};

        std::uintptr_t g_client_world_global = 0; ///< Global holding the client physics world.
        std::uintptr_t g_physics_off_branch  = 0; ///< The update's branch for physics off.

        /// Rumble manager's `clear(manager)`.
        using RumbleClear = void (*)(std::uintptr_t);

        RumbleClear    g_rumble_clear  = nullptr;
        std::uintptr_t g_rumble_return = 0; ///< A `ret` the skipped rumble update returns through.

        /// Mixer's `setMixGroupPause(mixer, group or null for the root, pause)`.
        using MixGroupPause = void (*)(std::uintptr_t, std::uintptr_t, bool);

        MixGroupPause  g_mix_group_pause = nullptr;
        std::uintptr_t g_mixer_global    = 0; ///< Global holding the audio mixer.

        std::uintptr_t g_prepare_return = 0; ///< Where a skipped updater prepare returns to.
        std::uintptr_t g_update_return  = 0; ///< Where a skipped updater update returns to.

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        mem::MidHook g_hook;
        mem::MidHook g_server_hook;
        mem::MidHook g_physics_hook;
        mem::MidHook g_rumble_hook;
        mem::MidHook g_prepare_hook;
        mem::MidHook g_update_hook;
        mem::MidHook g_stopwatch_trace_hook;
        std::mutex   g_trace_mutex;
        std::mutex   g_updater_mutex;
        // The mixer the audio pause was applied to, and the groups it left playing; main thread.
        std::uintptr_t              g_paused_mixer = 0;
        std::vector<std::uintptr_t> g_playing_groups;
#pragma clang diagnostic pop

        // Whether `size` bytes at `addr` are committed, readable memory.
        auto readable(std::uintptr_t addr, std::size_t size) -> bool {
            MEMORY_BASIC_INFORMATION info {};
            if (addr == 0 ||
                VirtualQuery(reinterpret_cast<const void *>(addr), &info, sizeof(info)) == 0) {
                return false;
            }
            constexpr DWORD k_readable = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                                         PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE |
                                         PAGE_EXECUTE_WRITECOPY;
            const auto end = reinterpret_cast<std::uintptr_t>(info.BaseAddress) + info.RegionSize;
            return info.State == MEM_COMMIT && (info.Protect & k_readable) != 0 &&
                   (info.Protect & PAGE_GUARD) == 0 && addr + size <= end;
        }

        // The printable C string at `addr`, or an empty one when there is none.
        auto readable_text(std::uintptr_t addr) -> std::string {
            constexpr std::size_t k_max = 96;
            std::string           text;
            for (std::size_t i = 0; i < k_max && readable(addr + i, 1); ++i) {
                const auto c = mem::read<char>(addr + i);
                if (c == '\0') {
                    return text;
                }
                if (c < ' ' || c > '~') {
                    text.clear();
                    return text;
                }
                text.push_back(c);
            }
            text.clear();
            return text;
        }

        // An entity updater's class name: it holds either the name or a type info led by it.
        auto updater_name(std::uintptr_t updater) -> std::string {
            const auto field = mem::read<std::uintptr_t>(updater + k_updater_name);
            if (auto direct = readable_text(field); direct.size() >= 3) {
                return direct;
            }
            if (readable(field, sizeof(std::uintptr_t))) {
                return readable_text(mem::read<std::uintptr_t>(field));
            }
            return {};
        }

        struct MixGroup {
            std::uintptr_t group {};
            std::uint16_t  index {};
            std::uint16_t  parent {};
            std::string    name;
        };

        // The mixer's groups after the root, as far as they can be read.
        auto mix_groups(std::uintptr_t mixer) -> std::vector<MixGroup> {
            std::vector<MixGroup> groups;
            if (!readable(mixer + k_mixer_groups, 0x14)) {
                return groups;
            }
            const auto              table  = mem::read<std::uintptr_t>(mixer + k_mixer_groups);
            const auto              stride = mem::read<std::uint32_t>(mixer + k_mixer_group_stride);
            const auto              count  = mem::read<std::uint32_t>(mixer + k_mixer_group_count);
            constexpr std::uint32_t k_max_groups = 512;
            for (std::uint32_t i = 1; i <= count && i < k_max_groups; ++i) {
                const auto entry = table + (std::uintptr_t {i} * stride);
                if (!readable(entry, sizeof(std::uintptr_t))) {
                    break;
                }
                const auto group = mem::read<std::uintptr_t>(entry);
                if (!readable(group + k_mix_group_name, 0x14)) {
                    continue;
                }
                groups.push_back({
                    .group  = group,
                    .index  = mem::read<std::uint16_t>(group + k_mix_group_index),
                    .parent = mem::read<std::uint16_t>(group + k_mix_group_parent),
                    .name   = readable_text(mem::read<std::uintptr_t>(group + k_mix_group_name)),
                });
            }
            return groups;
        }

        auto player_count(std::uintptr_t server) -> std::size_t {
            const auto manager = mem::read<std::uintptr_t>(server + k_server_player_manager);
            if (manager == 0) {
                return 0;
            }
            const auto begin = mem::read<std::uintptr_t>(manager + k_players_begin);
            const auto end   = mem::read<std::uintptr_t>(manager + k_players_end);
            return end >= begin ? (end - begin) / sizeof(std::uintptr_t) : 0;
        }

        auto client_physics_manager() -> std::uintptr_t {
            const auto world = mem::read<std::uintptr_t>(g_client_world_global);
            return world != 0 ? mem::read<std::uintptr_t>(world + k_world_physics_manager) : 0;
        }

        auto tracing() -> bool {
            auto &reg = registry();
            return reg.enabled<TraceHook>() && reg.config<TraceHook>().trace.get();
        }

        // Pauses game audio the way the engine's sound pause does, by pausing the root mix group,
        // then lets the menu, HUD and music groups play on. Without such a group, audio is left
        // alone rather than silencing the menu.
        void pause_audio() {
            if (g_mix_group_pause == nullptr || g_paused_mixer != 0) {
                return;
            }
            const auto                  mixer  = mem::read<std::uintptr_t>(g_mixer_global);
            const auto                  groups = mix_groups(mixer);
            std::vector<std::uintptr_t> playing;
            for (const MixGroup &group : groups) {
                const bool plays = mix_group_plays_while_paused(group.name);
                if (plays) {
                    playing.push_back(group.group);
                }
                if (tracing()) {
                    logger::get()->info("[Trace] mix group {} parent={} {:#x} {} {}",
                                        group.index,
                                        group.parent,
                                        group.group,
                                        plays ? "plays" : "pauses",
                                        group.name);
                }
            }
            if (playing.empty()) {
                logger::get()->info("NFSRivals PauseHook: audio left playing, no menu or music mix "
                                    "group among {} found",
                                    groups.size());
                return;
            }
            g_mix_group_pause(mixer, 0, true);
            for (const std::uintptr_t group : playing) {
                g_mix_group_pause(mixer, group, false);
            }
            g_paused_mixer   = mixer;
            g_playing_groups = std::move(playing);
        }

        // Undoes pause_audio() in reverse, on the same mixer only, so the counts stay balanced.
        void resume_audio() {
            const auto mixer = std::exchange(g_paused_mixer, 0);
            if (mixer == 0) {
                return;
            }
            if (mem::read<std::uintptr_t>(g_mixer_global) == mixer) {
                for (const std::uintptr_t group : g_playing_groups) {
                    g_mix_group_pause(mixer, group, true);
                }
                g_mix_group_pause(mixer, 0, false);
            }
            g_playing_groups.clear();
        }

        // Whether each client updater seen so far is skipped while frozen.
        auto updater_skips() -> std::unordered_map<std::uintptr_t, bool> & {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
            static std::unordered_map<std::uintptr_t, bool> instance;
#pragma clang diagnostic pop
            return instance;
        }

        // Whether `updater` is skipped while frozen, looking its class up once.
        auto skips_updater(std::uintptr_t updater, std::uint32_t pass) -> bool {
            const std::scoped_lock<std::mutex> lock(g_updater_mutex);
            auto                              &skips = updater_skips();
            if (const auto it = skips.find(updater); it != skips.end()) {
                return it->second;
            }
            const auto name = updater_name(updater);
            const bool skip = pause_skips_updater(name);
            skips.emplace(updater, skip);
            if (skip) {
                logger::get()->info("NFSRivals PauseHook: freezes updater {} (pass {}, {:#x})",
                                    name,
                                    pass,
                                    updater);
            } else if (tracing()) {
                logger::get()->info("[Trace] updater pass={} {:#x} name={}", pass, updater, name);
            }
            return skip;
        }

        // Main update, once per frame, main object in rsi: decides whether to freeze the world.
        struct PauseFrame {
            [[maybe_unused]] static constexpr std::string_view name = "Pause";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const std::uintptr_t main = regs.rsi;
                g_main.store(main, std::memory_order_relaxed);
                g_main_thread.store(GetCurrentThreadId(), std::memory_order_relaxed);
                g_main_frames.fetch_add(1, std::memory_order_relaxed);

                auto      &reg     = registry();
                const auto server  = mem::read<std::uintptr_t>(main + k_main_server);
                const bool want    = reg.enabled<PauseHook>() &&
                                     reg.config<PauseHook>().pause_in_menu.get() && server != 0 &&
                                     pause_menu_open();
                const auto players = want ? player_count(server) : 0;
                const bool freeze  = want && players == 1;
                if (g_freeze.exchange(freeze, std::memory_order_relaxed) != freeze) {
                    logger::get()->info("NFSRivals PauseHook: world {} ({} players)",
                                        freeze ? "frozen" : "running",
                                        players);
                    g_physics_skipped.store(0, std::memory_order_relaxed);
                    if (freeze) {
                        pause_audio();
                    } else {
                        resume_audio();
                    }
                }
                if (freeze) {
                    trace_frozen(server);
                }
            }

            // While tracing, once a second: whether anything still moves.
            static void trace_frozen(std::uintptr_t server) {
                static std::chrono::steady_clock::time_point last {};
                const auto                                   now = std::chrono::steady_clock::now();
                if (!tracing() || now - last < std::chrono::seconds(1)) {
                    return;
                }
                last             = now;
                const auto timer = mem::read<std::uintptr_t>(server + k_server_timer);
                const auto step  = player_vehicle_step();
                logger::get()->info(
                    "[Trace] pause: server ticks={} client physics skipped={} player=({:.2f}, "
                    "{:.2f}, {:.2f})",
                    timer != 0 ? mem::read<std::uint32_t>(timer) : 0U,
                    g_physics_skipped.load(std::memory_order_relaxed),
                    step ? step->latest.trans.at(0) : 0.0F,
                    step ? step->latest.trans.at(1) : 0.0F,
                    step ? step->latest.trans.at(2) : 0.0F);
            }
        };

        // Server update, where every path meets with the update's time in xmm6 and xmm7 and its
        // tick count in ebp; server in rsi. Freezing zeroes all three, as the engine does while
        // the player is not ready.
        struct ServerTime {
            [[maybe_unused]] static constexpr std::string_view name = "Pause";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (g_freeze.load(std::memory_order_relaxed)) {
                    regs.xmm6 = {};
                    regs.xmm7 = {};
                    regs.rbp  = 0;
                }
            }
        };

        // Physics manager update, right before it checks whether physics is enabled; manager in
        // rsi. Freezing sends the client's manager down the branch for physics off, which skips
        // the vehicle simulation and the world step but still processes added and removed bodies.
        struct PhysicsEnableCheck {
            [[maybe_unused]] static constexpr std::string_view name = "Pause";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (g_freeze.load(std::memory_order_relaxed) &&
                    regs.rsi == client_physics_manager()) {
                    regs.rip = g_physics_off_branch;
                    g_physics_skipped.fetch_add(1, std::memory_order_relaxed);
                }
            }
        };

        // Rumble manager's per-frame update entry, manager in rcx. Freezing drops every request
        // and stops the motors, as the engine does on level unload, and returns without sending,
        // so the controller does not keep repeating what it was doing.
        struct RumbleUpdate {
            [[maybe_unused]] static constexpr std::string_view name = "Pause";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (g_freeze.load(std::memory_order_relaxed)) {
                    g_rumble_clear(regs.rcx);
                    regs.rax = 0;
                    regs.rip = g_rumble_return;
                }
            }
        };

        // Entity update dispatcher, before an updater's prepare; updater in rcx, pass in rsi.
        // While frozen, a client updater that moves the world is not prepared, and returns no
        // context, as if it had nothing to do.
        struct PrepareGate {
            [[maybe_unused]] static constexpr std::string_view name = "Pause";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (g_freeze.load(std::memory_order_relaxed) &&
                    mem::read<std::int32_t>(regs.rsi + k_update_pass_realm) == 0 &&
                    skips_updater(regs.rcx, 0)) {
                    regs.rax = 0;
                    regs.rip = g_prepare_return;
                }
            }
        };

        // Entity update dispatcher, before an updater's update; updater in rcx, info in r13, pass
        // in rsi. While frozen, a client updater that moves the world is skipped; the freeze is
        // decided before the client's passes, so it is never prepared without being updated or
        // the other way round. While tracing, each client updater is logged once.
        struct UpdateGate {
            [[maybe_unused]] static constexpr std::string_view name = "Pause";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (mem::read<std::int32_t>(regs.rsi + k_update_pass_realm) != 0) {
                    return;
                }
                const bool frozen = g_freeze.load(std::memory_order_relaxed);
                if (!frozen && !tracing()) {
                    return;
                }
                const auto pass = mem::read<std::uint32_t>(regs.r13 + k_update_info_pass);
                if (skips_updater(regs.rcx, pass) && frozen) {
                    regs.rip = g_update_return;
                }
            }
        };

        // StopWatchEntity updater entry, updater in rcx: while tracing and frozen, logs the
        // running stopwatches once a second, to see whether a race timer is one of them.
        struct StopWatchTrace {
            [[maybe_unused]] static constexpr std::string_view name = "Pause";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (!g_freeze.load(std::memory_order_relaxed) || !tracing()) {
                    return;
                }
                static std::chrono::steady_clock::time_point last {};
                const std::scoped_lock<std::mutex>           lock(g_trace_mutex);
                const auto                                   now = std::chrono::steady_clock::now();
                if (now - last < std::chrono::seconds(1)) {
                    return;
                }
                last = now;
                const auto begin =
                    mem::read<std::uintptr_t>(regs.rcx + k_stopwatch_instances_begin);
                const auto end = mem::read<std::uintptr_t>(regs.rcx + k_stopwatch_instances_end);
                constexpr std::uintptr_t k_max_logged = 16;
                if (end < begin) {
                    return;
                }
                const auto count = (end - begin) / sizeof(std::uintptr_t);
                logger::get()->info("[Trace] stopwatch updater {:#x}: {} running", regs.rcx, count);
                for (std::uintptr_t i = 0; i < count && i < k_max_logged; ++i) {
                    const auto instance =
                        mem::read<std::uintptr_t>(begin + (i * sizeof(std::uintptr_t)));
                    logger::get()->info("[Trace]   stopwatch {:#x} elapsed={:.2f}",
                                        instance,
                                        mem::read<float>(instance + k_stopwatch_elapsed));
                }
            }
        };

        template<typename Functor>
        void install_optional(mem::MidHook                 &slot,
                              std::optional<std::uintptr_t> addr,
                              std::string_view              what) {
            if (!addr) {
                logger::get()->warn("NFSRivals PauseHook: {} not found", what);
                return;
            }
            auto result = mem::hook::make<Functor>(*addr);
            if (!result) {
                logger::get()->warn("NFSRivals PauseHook: {}: {}", what, result.error());
                return;
            }
            slot = std::move(*result);
        }
    } // namespace

    auto world_frozen() -> bool {
        return g_freeze.load(std::memory_order_relaxed);
    }

    auto last_main() -> std::uintptr_t {
        return g_main.load(std::memory_order_relaxed);
    }

    auto main_frame_count() -> std::uint64_t {
        return g_main_frames.load(std::memory_order_relaxed);
    }

    auto main_thread_id() -> std::uint32_t {
        return g_main_thread.load(std::memory_order_relaxed);
    }

    void resolve_menu_root(std::uintptr_t menu_root_clear) {
        // mov qword [menuRoot], 0: 11 bytes at +0x10, disp32 at +0x13.
        g_menu_root_global.store(
            menu_root_clear + 0x1B +
                static_cast<std::uintptr_t>(mem::read<std::int32_t>(menu_root_clear + 0x13)),
            std::memory_order_relaxed);
    }

    auto menu_root() -> std::uintptr_t {
        const auto global = g_menu_root_global.load(std::memory_order_relaxed);
        return global != 0 ? mem::read<std::uintptr_t>(global) : 0;
    }

    auto pause_menu_open() -> bool {
        const auto root = menu_root();
        if (root == 0 || mem::read<std::uint8_t>(root + k_widget_shown) == 0) {
            return false;
        }
        const auto data = mem::read<std::uintptr_t>(root + k_menu_root_data);
        return data != 0 && mem::read<std::uint8_t>(data + k_menu_data_in_garage) == 0;
    }
} // namespace games::nfs::rivals

namespace hooks {
    auto HookTraits<games::nfs::rivals::PauseHook>::install(const Addrs &addrs) -> bool {
        namespace nr = games::nfs::rivals;
        nr::resolve_menu_root(addrs.menu_root_clear.value());

        const auto physics = addrs.physics_enable_check.value();
        // mov rcx, [world] at +3, its disp32 at +6.
        nr::g_client_world_global = mem::insn::read_rel(addrs.client_physics_world_ref.value() + 6);
        nr::g_physics_off_branch  = physics + 0x0D;

        auto physics_hook = mem::hook::make<nr::PhysicsEnableCheck>(physics);
        if (!physics_hook) {
            logger::get()->error("NFSRivals PauseHook: {}", physics_hook.error());
            return false;
        }
        auto server = mem::hook::make<nr::ServerTime>(addrs.server_update_time.value());
        if (!server) {
            logger::get()->error("NFSRivals PauseHook: {}", server.error());
            return false;
        }
        auto frame = mem::hook::make<nr::PauseFrame>(addrs.main_pause_scale.value());
        if (!frame) {
            logger::get()->error("NFSRivals PauseHook: {}", frame.error());
            return false;
        }
        nr::g_physics_hook = std::move(*physics_hook);
        nr::g_server_hook  = std::move(*server);
        nr::g_hook         = std::move(*frame);

        // The rumble clear's ret, which the skipped update returns through, must be a plain one.
        if (addrs.rumble_clear &&
            mem::read<std::uint8_t>(*addrs.rumble_clear + nr::k_rumble_clear_ret) == 0xC3) {
            nr::g_rumble_clear  = reinterpret_cast<nr::RumbleClear>(*addrs.rumble_clear);
            nr::g_rumble_return = *addrs.rumble_clear + nr::k_rumble_clear_ret;
            nr::install_optional<nr::RumbleUpdate>(nr::g_rumble_hook,
                                                   addrs.rumble_update,
                                                   "rumble update");
        } else {
            logger::get()->warn("NFSRivals PauseHook: rumble clear not as expected, rumble left "
                                "running while paused");
        }
        if (addrs.audio_mixer_ref && addrs.mix_group_pause) {
            // mov rcx, [mixer]: disp32 at +3.
            nr::g_mixer_global    = mem::insn::read_rel(*addrs.audio_mixer_ref + 3);
            nr::g_mix_group_pause = reinterpret_cast<nr::MixGroupPause>(*addrs.mix_group_pause);
        } else {
            logger::get()->warn("NFSRivals PauseHook: audio mixer not found, game audio left "
                                "playing while paused");
        }
        // Updaters are skipped only with both gates, so none is ever prepared without its update.
        if (addrs.entity_prepare_call && addrs.entity_update_call) {
            nr::g_prepare_return = *addrs.entity_prepare_call + nr::k_prepare_call_return;
            nr::g_update_return  = *addrs.entity_update_call + nr::k_update_call_return;
            nr::install_optional<nr::UpdateGate>(nr::g_update_hook,
                                                 addrs.entity_update_call,
                                                 "entity update call");
            if (nr::g_update_hook) {
                nr::install_optional<nr::PrepareGate>(nr::g_prepare_hook,
                                                      addrs.entity_prepare_call,
                                                      "entity prepare call");
                if (!nr::g_prepare_hook) {
                    nr::g_update_hook.reset();
                }
            }
        } else {
            logger::get()->warn("NFSRivals PauseHook: entity update dispatcher not found, race "
                                "timers, tire sounds and distant cars left running while paused");
        }
        nr::install_optional<nr::StopWatchTrace>(nr::g_stopwatch_trace_hook,
                                                 addrs.stopwatch_update,
                                                 "stopwatch update (trace only)");

        logger::get()->info("NFSRivals PauseHook: installed at 0x{:X}, 0x{:X} and 0x{:X}",
                            addrs.main_pause_scale.value(),
                            addrs.server_update_time.value(),
                            physics);
        return true;
    }
} // namespace hooks
