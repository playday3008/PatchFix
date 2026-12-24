#include "games/nfs/rivals/hooks/pause.hpp"

#include <cstddef>
#include <cstdint>

#include <algorithm>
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

#include "core/diagnostics/callback_lock.hpp"
#include "core/mem/address.hpp"
#include "core/mem/hook.hpp"
#include "core/mem/insn.hpp"
#include "core/mem/lifetime.hpp"
#include "core/mem/write.hpp"

#include "games/nfs/rivals/entry_check.hpp"
#include "games/nfs/rivals/registry.hpp"
#include "games/nfs/rivals/structs.hpp"

namespace games::nfs::rivals {
    namespace {
        using diagnostics::CallbackMutex;
        using diagnostics::CallbackScope;
        using diagnostics::release_after_fault;

        // Set by resolve_menu_root() at install.
        std::atomic<std::uintptr_t> g_menu_root_global {0};

        std::atomic<std::uintptr_t> g_main {0};
        std::atomic<std::uint32_t>  g_main_thread {0};
        std::atomic<std::uint64_t>  g_main_frames {0};

        // Written by the main update and read by the server update, which runs on a job thread
        // when the server is asynchronous, and by the client physics update.
        std::atomic<bool> g_freeze {false};
        // Set once any Pause callback faulted: the world is never frozen again this session, since
        // a world frozen only in part is worse than one that does not pause.
        std::atomic<bool> g_pause_dead {false};

        // PauseFrame on another thread can store g_freeze after a fault cleared it, so every
        // reader goes through here.
        auto frozen() -> bool {
            return g_freeze.load(std::memory_order_relaxed) &&
                   !g_pause_dead.load(std::memory_order_relaxed);
        }

        // Whether the client updater gates skip, written only by PauseFrame, once a frame before
        // the client's passes, or at its own fault. A fault elsewhere ends the freeze at the next
        // frame instead of in the middle of a pass, so no updater whose prepare was skipped is
        // updated unprepared.
        std::atomic<bool> g_gate_freeze {false};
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

        std::uintptr_t g_client_context_global = 0; ///< Global holding the client context.
        std::uintptr_t g_server_global         = 0; ///< Global holding the server.

        /// Emitter time scale while frozen: barely above 0, since 0 skips every emitter update.
        constexpr float k_frozen_particle_scale = 1e-6F;

        // Particle hold; main thread only.
        std::uintptr_t g_emitter_manager_global = 0;    ///< Global holding the emitter manager.
        std::uintptr_t g_held_emitter_manager   = 0;    ///< Manager whose time scale is held.
        float          g_emitter_time_scale     = 1.0F; ///< Its scale before the hold.

        std::uintptr_t g_ginsu_return = 0; ///< Where a silenced Ginsu render returns through.

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        mem::MidHook g_hook;
        mem::MidHook g_server_hook;
        mem::MidHook g_physics_hook;
        mem::MidHook g_rumble_hook;
        mem::MidHook g_prepare_hook;
        mem::MidHook g_update_hook;
        mem::MidHook g_clock_hook;
        mem::MidHook g_ginsu_hook;
        mem::MidHook g_ai_director_hook;

        CallbackMutex<std::mutex> g_updater_mutex;
        // The mixer the audio pause was applied to, and the groups it left playing; main thread.
        std::uintptr_t              g_paused_mixer = 0;
        std::vector<std::uintptr_t> g_playing_groups;
#pragma clang diagnostic pop

        // How many bytes from `addr` on are committed, readable memory, up to the end of its
        // region; 0 when `addr` itself is not.
        auto readable_bytes(std::uintptr_t addr) -> std::size_t {
            MEMORY_BASIC_INFORMATION info {};
            if (addr == 0 ||
                VirtualQuery(reinterpret_cast<const void *>(addr), &info, sizeof(info)) == 0) {
                return 0;
            }
            constexpr DWORD k_readable = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                                         PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE |
                                         PAGE_EXECUTE_WRITECOPY;
            if (info.State != MEM_COMMIT || (info.Protect & k_readable) == 0 ||
                (info.Protect & PAGE_GUARD) != 0) {
                return 0;
            }
            return mem::address_of(info.BaseAddress) + info.RegionSize - addr;
        }

        // Whether `size` bytes at `addr` are committed, readable memory.
        auto readable(std::uintptr_t addr, std::size_t size) -> bool {
            return readable_bytes(addr) >= size;
        }

        // The printable C string at `addr`, or an empty one when there is none.
        auto readable_text(std::uintptr_t addr) -> std::string {
            constexpr std::size_t k_max = 96;
            const std::size_t     limit = std::min(k_max, readable_bytes(addr));
            std::string           text;
            for (std::size_t i = 0; i < limit; ++i) {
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

        // An entity updater's class name: it holds either the name or the type info data that has
        // it.
        auto updater_name(std::uintptr_t updater) -> std::string {
            const auto field =
                mem::address_of(mem::start_lifetime_as<const fb::EntityUpdater>(updater)->Name);
            if (auto direct = readable_text(field); direct.size() >= 3) {
                return direct;
            }
            if (readable(field, sizeof(fb::TypeInfoData))) {
                return readable_text(
                    mem::address_of(mem::start_lifetime_as<const fb::TypeInfoData>(field)->Name));
            }
            return {};
        }

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Winvalid-offsetof"
        // The mixer's fields mix_groups() reads, GroupStates through GroupCount.
        constexpr std::size_t k_mixer_group_fields = offsetof(fb::AudioMixer, GroupCount) +
                                                     sizeof(fb::AudioMixer::GroupCount) -
                                                     offsetof(fb::AudioMixer, GroupStates);
        // A group's fields mix_groups() reads, Name through ParentGroupIndex.
        constexpr std::size_t k_mix_group_first  = offsetof(fb::MixGroup, Name);
        constexpr std::size_t k_mix_group_fields = offsetof(fb::MixGroup, ParentGroupIndex) +
                                                   sizeof(fb::MixGroup::ParentGroupIndex) -
                                                   k_mix_group_first;
#pragma clang diagnostic pop

        struct MixGroupInfo {
            std::uintptr_t group {};
            std::uint16_t  index {};
            std::uint16_t  parent {};
            std::string    name;
        };

        // The mixer's groups after the root, as far as they can be read.
        auto mix_groups(std::uintptr_t mixer) -> std::vector<MixGroupInfo> {
            std::vector<MixGroupInfo> groups;
            if (!readable(mixer + offsetof(fb::AudioMixer, GroupStates), k_mixer_group_fields)) {
                return groups;
            }
            const auto             &fields = *mem::start_lifetime_as<const fb::AudioMixer>(mixer);
            const auto              table  = mem::address_of(fields.GroupStates);
            const auto              stride = fields.GroupStride;
            const auto              count  = fields.GroupCount;
            constexpr std::uint32_t k_max_groups = 512;
            // Entries are GroupStride bytes apart, not sizeof(MixGroupEntry).
            for (std::uint32_t i = 1; i <= count && i < k_max_groups; ++i) {
                const auto entry = table + (std::uintptr_t {i} * stride);
                if (!readable(entry, sizeof(std::uintptr_t))) {
                    break;
                }
                const fb::MixGroup *group =
                    mem::start_lifetime_as<const fb::MixGroupEntry>(entry)->Group;
                if (!readable(mem::address_of(group) + k_mix_group_first, k_mix_group_fields)) {
                    continue;
                }
                groups.push_back({
                    .group  = mem::address_of(group),
                    .index  = group->GroupIndex,
                    .parent = group->ParentGroupIndex,
                    .name   = readable_text(mem::address_of(group->Name)),
                });
            }
            return groups;
        }

        auto player_count(const fb::LocalServer &server) -> std::size_t {
            const fb::PlayerManager *manager = server.PlayerManager;
            if (manager == nullptr) {
                return 0;
            }
            const auto begin = mem::address_of(manager->PlayersBegin);
            const auto end   = mem::address_of(manager->PlayersEnd);
            return end >= begin ? (end - begin) / sizeof(std::uintptr_t) : 0;
        }

        auto client_physics_manager() -> std::uintptr_t {
            const auto world = mem::read<std::uintptr_t>(g_client_world_global);
            return world != 0
                       ? mem::address_of(
                             mem::start_lifetime_as<const fb::PhysicsWorld>(world)->PhysicsManager)
                       : 0;
        }

        auto tracing() -> bool {
            auto &reg = registry();
            return reg.enabled<TraceHook>() && reg.config<TraceHook>().trace.get();
        }

        // Whether a group above `group` plays while paused. A group is paused while the pause
        // counts along its chain of parents add up above 0, so unpausing such a group already
        // lets `group` play, and unpausing `group` as well would mask a pause of its own.
        auto ancestor_plays(const MixGroupInfo &group, const std::vector<MixGroupInfo> &groups)
            -> bool {
            constexpr int k_max_depth = 32;
            auto          parent      = group.parent;
            for (int depth = 0; parent != 0 && depth < k_max_depth; ++depth) {
                const auto it = std::ranges::find(groups, parent, &MixGroupInfo::index);
                if (it == groups.end()) {
                    return false;
                }
                if (mix_group_plays_while_paused(it->name)) {
                    return true;
                }
                parent = it->parent;
            }
            return false;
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
            for (const MixGroupInfo &group : groups) {
                const bool plays = mix_group_plays_while_paused(group.name);
                if (plays && !ancestor_plays(group, groups)) {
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

        // The client's and the server's network time stopwatches, or 0 while either is not up or
        // was not found. Race times and pursuit tech durations are deadlines on these clocks.
        auto client_stopwatch() -> std::uintptr_t {
            if (g_client_context_global == 0) {
                return 0;
            }
            const auto             context = mem::read<std::uintptr_t>(g_client_context_global);
            const fb::PeerManager *peers =
                context != 0 ? mem::start_lifetime_as<const fb::ClientContext>(context)->Peers
                             : nullptr;
            const fb::Peer *peer = peers != nullptr ? peers->ClientPeer : nullptr;
            return peer != nullptr ? mem::address_of(&peer->Stopwatch) : 0;
        }

        auto server_stopwatch() -> std::uintptr_t {
            if (g_server_global == 0) {
                return 0;
            }
            const auto      server = mem::read<std::uintptr_t>(g_server_global);
            const fb::Peer *peer =
                server != 0 ? mem::start_lifetime_as<const fb::LocalServer>(server)->Peer : nullptr;
            return peer != nullptr ? mem::address_of(&peer->Stopwatch) : 0;
        }

        // Slows every particle emitter to a near standstill, or puts its time scale back, on the
        // same manager only.
        void hold_particles(bool hold) {
            if (g_emitter_manager_global == 0) {
                return;
            }
            const auto manager = mem::read<std::uintptr_t>(g_emitter_manager_global);
            if (hold) {
                if (manager != 0 && g_held_emitter_manager == 0) {
                    g_held_emitter_manager = manager;
                    g_emitter_time_scale   = std::exchange(
                        mem::start_lifetime_as<fb::EmitterManager>(manager)->TimeScale,
                        k_frozen_particle_scale);
                }
                return;
            }
            const auto held = std::exchange(g_held_emitter_manager, 0);
            if (held != 0 && held == manager) {
                mem::start_lifetime_as<fb::EmitterManager>(manager)->TimeScale =
                    g_emitter_time_scale;
            }
        }

        // Thaws the world: what PauseFrame does when the menu closes. Main thread only, for the
        // audio and particle state.
        void release_freeze() {
            g_freeze.store(false, std::memory_order_relaxed);
            resume_audio();
            hold_particles(false);
        }

        // Every Pause callback: opens its CallbackScope first thing, and after a fault stops the
        // pause for good. The other threads' callbacks stop holding their part at once; the audio
        // and particles are main-thread state, put back here on the main thread and otherwise by
        // the next PauseFrame.
        struct PauseCallback {
            static void on_fault() {
                release_after_fault();
                g_pause_dead.store(true, std::memory_order_relaxed);
                g_freeze.store(false, std::memory_order_relaxed);
                if (GetCurrentThreadId() == g_main_thread.load(std::memory_order_relaxed)) {
                    release_freeze();
                }
            }
        };

        // Whether the client updaters of each class seen so far are skipped while frozen, by the
        // class's name field, which points into static data. An updater's own address could be
        // reused by another class after a level unloads.
        auto updater_skips() -> std::unordered_map<std::uintptr_t, bool> & {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
            static std::unordered_map<std::uintptr_t, bool> instance;
#pragma clang diagnostic pop
            return instance;
        }

        // Whether `updater` is skipped while frozen, looking its class up once.
        auto skips_updater(std::uintptr_t updater, std::uint32_t pass) -> bool {
            const std::scoped_lock<CallbackMutex<std::mutex>> lock(g_updater_mutex);
            auto                                             &skips = updater_skips();
            const auto                                        key =
                mem::address_of(mem::start_lifetime_as<const fb::EntityUpdater>(updater)->Name);
            if (const auto it = skips.find(key); it != skips.end()) {
                return it->second;
            }
            const auto name = updater_name(updater);
            const bool skip = pause_skips_updater(name);
            skips.emplace(key, skip);
            if (skip) {
                logger::get()->info("NFSRivals PauseHook: skips updater {} while frozen (pass {}, "
                                    "{:#x})",
                                    name,
                                    pass,
                                    updater);
            } else if (tracing()) {
                logger::get()->info("[Trace] updater pass={} {:#x} name={}", pass, updater, name);
            }
            return skip;
        }

        // Main update, once per frame, main object in rsi: decides whether to freeze the world.
        struct PauseFrame : PauseCallback {
            [[maybe_unused]] static constexpr std::string_view name = "Pause";

            // Never runs again after its own fault, so it lets the gates go now; it runs before
            // the client's passes, so none is cut in the middle.
            [[maybe_unused]] static void on_fault() {
                g_gate_freeze.store(false, std::memory_order_relaxed);
                PauseCallback::on_fault();
            }

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const CallbackScope  scope;
                const std::uintptr_t main = regs.rsi;
                g_main.store(main, std::memory_order_relaxed);
                g_main_thread.store(GetCurrentThreadId(), std::memory_order_relaxed);
                g_main_frames.fetch_add(1, std::memory_order_relaxed);
                if (g_pause_dead.load(std::memory_order_relaxed)) {
                    g_gate_freeze.store(false, std::memory_order_relaxed);
                    release_freeze();
                    return;
                }

                auto                  &reg = registry();
                const fb::LocalServer *server =
                    mem::start_lifetime_as<const fb::GameMain>(main)->Server;
                const bool want    = reg.enabled<PauseHook>() &&
                                     reg.config<PauseHook>().pause_in_menu.get() &&
                                     server != nullptr && pause_menu_open();
                const auto players = want ? player_count(*server) : 0;
                const bool freeze  = want && players == 1;
                g_gate_freeze.store(freeze, std::memory_order_relaxed);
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
                    hold_particles(freeze);
                }
                if (freeze) {
                    trace_frozen(*server);
                }
            }

            // While tracing, once a second: whether anything still moves.
            static void trace_frozen(const fb::LocalServer &server) {
                static std::chrono::steady_clock::time_point last {};
                const auto                                   now = std::chrono::steady_clock::now();
                if (!tracing() || now - last < std::chrono::seconds(1)) {
                    return;
                }
                last                                = now;
                const fb::ServerTimer *timer        = server.Timer;
                const auto             step         = player_vehicle_step();
                const auto             client_clock = client_stopwatch();
                const auto             server_clock = server_stopwatch();
                logger::get()->info(
                    "[Trace] pause: server ticks={} client physics skipped={} player=({:.2f}, "
                    "{:.2f}, {:.2f}) clocks client={:.3f} server={:.3f}",
                    timer != nullptr ? timer->Ticks : 0U,
                    g_physics_skipped.load(std::memory_order_relaxed),
                    step ? step->latest.trans.at(0) : 0.0F,
                    step ? step->latest.trans.at(1) : 0.0F,
                    step ? step->latest.trans.at(2) : 0.0F,
                    client_clock != 0
                        ? mem::start_lifetime_as<const fb::Stopwatch>(client_clock)->Total
                        : 0.0,
                    server_clock != 0
                        ? mem::start_lifetime_as<const fb::Stopwatch>(server_clock)->Total
                        : 0.0);
            }
        };

        // Server update, where every path meets with the update's time in xmm6 and xmm7 and its
        // tick count in ebp; server in rsi. Freezing zeroes all three, as the engine does while
        // the player is not ready.
        struct StopServerTime : PauseCallback {
            [[maybe_unused]] static constexpr std::string_view name = "Pause";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const CallbackScope scope;
                if (frozen()) {
                    regs.xmm6 = {};
                    regs.xmm7 = {};
                    regs.rbp  = 0;
                }
            }
        };

        // Physics manager update, right before it checks whether physics is enabled; manager in
        // rsi. Freezing sends the client's manager down the branch for physics off, which skips
        // the vehicle simulation and the world step but still processes added and removed bodies.
        struct PhysicsEnableCheck : PauseCallback {
            [[maybe_unused]] static constexpr std::string_view name = "Pause";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const CallbackScope scope;
                if (frozen() && regs.rsi == client_physics_manager()) {
                    regs.rip = g_physics_off_branch;
                    g_physics_skipped.fetch_add(1, std::memory_order_relaxed);
                }
            }
        };

        // Rumble manager's per-frame update entry, manager in rcx. Freezing drops every request
        // and stops the motors, as the engine does on level unload, and returns without sending,
        // so the controller does not keep repeating what it was doing.
        struct RumbleUpdate : PauseCallback {
            [[maybe_unused]] static constexpr std::string_view name = "Pause";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const CallbackScope scope;
                if (frozen()) {
                    g_rumble_clear(regs.rcx);
                    regs.rax = 0;
                    regs.rip = g_rumble_return;
                }
            }
        };

        // Network clock stopwatch update, before it takes the time since its last read;
        // QueryPerformanceCounter in rax, stopwatch in rbx. While frozen, the client's and the
        // server's clocks are read as if no time had passed, so deadlines on them (race times,
        // pursuit tech) hold, and they go on from the same time afterwards.
        struct ClockAdvance : PauseCallback {
            [[maybe_unused]] static constexpr std::string_view name = "Pause";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const CallbackScope scope;
                if (!frozen()) {
                    return;
                }
                const std::uintptr_t stopwatch = regs.rbx;
                if (stopwatch == client_stopwatch() || stopwatch == server_stopwatch()) {
                    mem::start_lifetime_as<fb::Stopwatch>(stopwatch)->LastQpc = regs.rax;
                }
            }
        };

        // Ginsu player's render on the audio thread, before its check for engine data; player in
        // rbx, render context in r13. The mixer's pause stops a sound's updates but not its
        // render, so a paused engine would keep repeating its last grains. While frozen, the
        // render of a player with engine data instead returns a block of silence of the
        // requested length as rendered, leaving the player's state as it was. A player without
        // engine data renders nothing either way and is left to the game, so its voice ends.
        struct GinsuRender : PauseCallback {
            [[maybe_unused]] static constexpr std::string_view name = "Pause";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const CallbackScope scope;
                if (!frozen()) {
                    return;
                }
                const auto &player  = *mem::start_lifetime_as<const fb::GinsuPlayer>(regs.rbx);
                auto       &context = *mem::start_lifetime_as<fb::GinsuRenderContext>(regs.r13);
                if (player.HasData == 0) {
                    return;
                }
                const auto             samples  = player.SamplesRequested;
                const auto             channels = player.Channels;
                const fb::AudioBuffer *buffer   = context.Output;
                const auto             data     = mem::address_of(buffer->Data);
                const auto             stride   = buffer->Stride;
                for (std::uint8_t channel = 0; channel < channels && samples > 0; ++channel) {
                    std::ranges::fill(mem::span_at<float>(data + (std::uintptr_t {channel} *
                                                                  stride * sizeof(float)),
                                                          static_cast<std::size_t>(samples)),
                                      0.0F);
                }
                context.Samples    = samples;
                context.SampleRate = player.SampleRate;
                regs.rax           = 1;
                regs.rip           = g_ginsu_return;
            }
        };

        // ClientAiDirectorEntity's update entry, update info in rdx. The director moves distant AI
        // drivers, the moving arrows on the map, along their heading by the info's frame time;
        // it is not run by the update dispatcher, so the updater gates miss it. While frozen it
        // gets a copy of the info with no frame time, the only field it reads.
        struct AiDirectorUpdate : PauseCallback {
            [[maybe_unused]] static constexpr std::string_view name = "Pause";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const CallbackScope scope;
                if (!frozen()) {
                    return;
                }
                alignas(16) thread_local fb::UpdateInfo frozen_info {};
                frozen_info    = *mem::start_lifetime_as<const fb::UpdateInfo>(regs.rdx);
                frozen_info.Dt = 0.0F;
                regs.rdx       = mem::address_of(&frozen_info);
            }
        };

        // Entity update dispatcher, before an updater's prepare; updater in rcx, pass in rsi, info
        // in r15.
        // While frozen, a client updater that moves the world is not prepared, and returns no
        // context, as if it had nothing to do.
        struct PrepareGate : PauseCallback {
            [[maybe_unused]] static constexpr std::string_view name = "Pause";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const CallbackScope scope;
                if (g_gate_freeze.load(std::memory_order_relaxed) &&
                    mem::start_lifetime_as<const fb::EntityUpdatePass>(regs.rsi)->Realm == 0 &&
                    skips_updater(regs.rcx,
                                  mem::start_lifetime_as<const fb::UpdateInfo>(regs.r15)->Pass)) {
                    regs.rax = 0;
                    regs.rip = g_prepare_return;
                }
            }
        };

        // Entity update dispatcher, before an updater's update; updater in rcx, info in r13, pass
        // in rsi. While frozen, a client updater that moves the world is skipped; the freeze is
        // decided before the client's passes, so it is never prepared without being updated or
        // the other way round. While tracing, each client updater is logged once.
        struct UpdateGate : PauseCallback {
            [[maybe_unused]] static constexpr std::string_view name = "Pause";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const CallbackScope scope;
                if (mem::start_lifetime_as<const fb::EntityUpdatePass>(regs.rsi)->Realm != 0) {
                    return;
                }
                const bool frozen = g_gate_freeze.load(std::memory_order_relaxed);
                if (!frozen && !tracing()) {
                    return;
                }
                const auto pass = mem::start_lifetime_as<const fb::UpdateInfo>(regs.r13)->Pass;
                if (skips_updater(regs.rcx, pass) && frozen) {
                    regs.rip = g_update_return;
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
        return frozen();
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
        if (root == 0 ||
            mem::start_lifetime_as<const fb::ClientUIMenuRootWidgetEntity>(root)->Shown == 0) {
            return false;
        }
        const void *data =
            mem::start_lifetime_as<const fb::ClientUIMenuRootWidgetEntity>(root)->Data;
        // The menu root's data is a UIMenuRootWidgetEntityData, whose IsInGarage marks the
        // hideout's menu rather than the pause menu.
        return data != nullptr &&
               !mem::start_lifetime_as<const fb::UIMenuRootWidgetEntityData>(data)->IsInGarage;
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
        auto server = mem::hook::make<nr::StopServerTime>(addrs.server_update_time.value());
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
        using Data = games::game_data<games::nfs::Rivals>;
        if (addrs.rumble_clear &&
            nr::entry_matches(*addrs.rumble_clear, Data::rumble_clear_entry) &&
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
        if (addrs.audio_mixer_ref && addrs.mix_group_pause &&
            nr::entry_matches(*addrs.mix_group_pause, Data::mix_group_pause_entry)) {
            // mov rcx, [mixer]: disp32 at +3.
            nr::g_mixer_global    = mem::insn::read_rel(*addrs.audio_mixer_ref + 3);
            nr::g_mix_group_pause = reinterpret_cast<nr::MixGroupPause>(*addrs.mix_group_pause);
        } else {
            logger::get()->warn("NFSRivals PauseHook: audio mixer not found, game audio left "
                                "playing while paused");
        }
        if (addrs.client_clock_ref && addrs.server_clock_ref) {
            // mov rax, [global]: disp32 at +3.
            nr::g_client_context_global = mem::insn::read_rel(*addrs.client_clock_ref + 3);
            nr::g_server_global         = mem::insn::read_rel(*addrs.server_clock_ref + 3);
            nr::install_optional<nr::ClockAdvance>(nr::g_clock_hook,
                                                   addrs.stopwatch_advance,
                                                   "network clock update");
        } else {
            logger::get()->warn("NFSRivals PauseHook: network clocks not found, race times and "
                                "pursuit tech left running while paused");
        }
        if (addrs.emitter_manager_ref) {
            // mov [manager], rdi: disp32 at +3.
            nr::g_emitter_manager_global = mem::insn::read_rel(*addrs.emitter_manager_ref + 3);
        } else {
            logger::get()->warn("NFSRivals PauseHook: particle emitter manager not found, "
                                "particles left moving while paused");
        }
        if (addrs.ginsu_render_active) {
            nr::g_ginsu_return = *addrs.ginsu_render_active + nr::k_ginsu_early_return;
        }
        nr::install_optional<nr::GinsuRender>(nr::g_ginsu_hook,
                                              addrs.ginsu_render_active,
                                              "engine sound render");
        nr::install_optional<nr::AiDirectorUpdate>(nr::g_ai_director_hook,
                                                   addrs.ai_director_update,
                                                   "AI director update");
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

        logger::get()->info("NFSRivals PauseHook: installed at 0x{:X}, 0x{:X} and 0x{:X}",
                            addrs.main_pause_scale.value(),
                            addrs.server_update_time.value(),
                            physics);
        return true;
    }
} // namespace hooks
