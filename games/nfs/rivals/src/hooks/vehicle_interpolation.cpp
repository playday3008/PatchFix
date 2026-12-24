#include "games/nfs/rivals/hooks/vehicle_interpolation.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <mutex>
#include <optional>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include <Windows.h>

#include "core/logger.hpp"

#include "core/diagnostics/callback_lock.hpp"
#include "core/diagnostics/seh_guard.hpp"
#include "core/mem/address.hpp"
#include "core/mem/hook.hpp"
#include "core/mem/insn.hpp"
#include "core/mem/lifetime.hpp"
#include "core/mem/write.hpp"

#include "games/nfs/rivals/entry_check.hpp"
#include "games/nfs/rivals/hooks/tick_camera.hpp"
#include "games/nfs/rivals/registry.hpp"
#include "games/nfs/rivals/structs.hpp"
#include "games/nfs/rivals/transform_interp.hpp"

namespace games::nfs::rivals {
    namespace {
        using diagnostics::CallbackMutex;
        using diagnostics::CallbackScope;
        using diagnostics::release_after_fault;

        /// `Entity::setTransform(entity, transform, notifyPhysics)`: writes the root slot, then
        /// updates the entity's components; a nonzero third argument also moves the Havok proxy.
        /// The transform is read with aligned loads.
        using SetTransform = void (*)(std::uintptr_t, const LinearTransform *, std::uintptr_t);

        /// `ProxyPropertyWriter<LinearTransform>::operator=(writer, value)`: stores the value and
        /// copies it into every connected field. The value is read with aligned loads.
        using SetProperty = void (*)(fb::TransformPropertyWriter *, const LinearTransform *);

        /// Getter for a physics body's linear velocity (a zero vector while the body is inactive).
        using GetVelocity = const Vector4 *(*)(void *);

        SetTransform g_set_transform = nullptr;
        SetProperty  g_set_property  = nullptr;
        GetVelocity  g_get_velocity  = nullptr;

        /// `ClientRaceLightComponent::onPostPhysicsUpdateSync(light, updateInfo)`.
        using LightUpdate = fb::ClientRaceLightComponentVtable::OnPostPhysicsUpdateSyncFn;

        std::uintptr_t g_light_vtable = 0;       ///< Light component vtable, once patched.
        LightUpdate    g_light_update = nullptr; ///< The game's light update the slot held.

        // The active aero component (spoilers, air brakes) is a `ClientAnimationComponent`: the
        // getType of the vtable AERO_COMPONENT_VTABLE stores returns that type.

        /// Active aero component's per-tick update, `update(component, updateInfo)`.
        using AeroUpdate = fb::ClientAnimationComponentVtable::UpdateFn;

        /// `ProxyPropertyWriter<float>::operator=(writer, value)`: stores the value and copies it
        /// into every connected field.
        using SetFloat = void (*)(fb::FloatPropertyWriter *, const float *);

        std::uintptr_t g_aero_vtable = 0;       ///< Active aero component vtable, once patched.
        AeroUpdate     g_aero_update = nullptr; ///< The game's aero update the slot held.
        SetFloat       g_set_float   = nullptr;

        using AeroValues = decltype(fb::ClientAnimationComponent::Values);

        struct TrackedAero {
            std::uintptr_t component {};
            AeroValues     prev {}; ///< Its values before the tick that last updated it.
            std::uint32_t  tick {}; ///< That tick, as counted by g_tick_count.
        };

        constexpr std::size_t k_fx_wheel_count =
            std::tuple_size_v<decltype(fb::ClientFxComponent::WheelStates)>;

        /// `ClientFxComponent` update of one effect group, `update(group, culled)`.
        using FxGroupUpdate = void (*)(std::uintptr_t, std::uintptr_t);

        FxGroupUpdate g_fx_group_update = nullptr;

        /// This thread is the plugin running the update.
        thread_local bool t_fx_replaying = false;

        /// `setEffectTransform(manager, handle, transform)`: moves the running effect `handle`
        /// names. The transform is read with aligned loads.
        using SetEffectTransform = std::uint8_t (*)(std::uintptr_t,
                                                    std::uint32_t,
                                                    const LinearTransform *);

        SetEffectTransform g_set_effect_transform = nullptr;
        std::uintptr_t     g_effect_manager       = 0; ///< Global holding the effect manager.

        /// Where a tick placed one FX component's wheel effects, relative to the vehicle root it
        /// placed them from.
        struct TrackedWheelFx {
            std::uintptr_t                                component {};
            std::uintptr_t                                vtable {}; ///< Component's, then.
            std::array<LinearTransform, k_fx_wheel_count> local {};
            std::uint8_t                                  placed {}; ///< Bit `i`: wheel `i`.
        };

        /// An effect group a tick placed, with the FX component that owns it and that component's
        /// vtable as seen then, so the group is only reached through a component still alive.
        struct TrackedFxGroup {
            std::uintptr_t group {};
            std::uintptr_t component {};
            std::uintptr_t vtable {};
        };

        struct TrackedVehicle {
            std::uintptr_t  entity {};
            VehiclePose     pose;                   ///< Root and body transform.
            VehiclePose     cache_pose;             ///< `RaceVehicleTransform`.
            LinearTransform shown;                  ///< Root pose written this frame.
            VectorHistory   velocity;               ///< Physics body's linear velocity.
            VectorHistory   acceleration;           ///< Entity's acceleration.
            Vector4         velocity_now;           ///< Velocity blended for this frame.
            Vector4         acceleration_now;       ///< Acceleration blended for this frame.
            bool            overwritten {false};    ///< Root holds an interpolated pose.
            bool            snapped {false};        ///< A tick this frame was a jump, not blended.
            std::vector<std::uintptr_t> lights;     ///< Its `ClientRaceLightComponent`s.
            std::vector<TrackedAero>    aero;       ///< Its active aero components.
            std::vector<TrackedFxGroup> fx_groups;  ///< Effect groups its latest ticks placed.
            std::vector<TrackedFxGroup> fx_pending; ///< Effect groups this frame's ticks placed.
            std::vector<TrackedWheelFx> wheel_fx;   ///< Wheel effects its latest ticks placed.
            std::vector<TrackedWheelFx> wheel_fx_pending; ///< Wheel effects this frame's ticks
                                                          ///< placed.
        };

        // Every callback runs on the client's main thread except possibly the destructor hook,
        // and setTransform can re-enter the destructor hook, hence a recursive mutex.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        CallbackMutex<std::recursive_mutex> g_mutex;

        mem::MidHook g_register_hook;
        mem::MidHook g_forget_hook;
        mem::MidHook g_tick_hook;
        mem::MidHook g_camera_hook;
        mem::MidHook g_frame_hook;
        mem::MidHook g_reset_hook;
        mem::MidHook g_sway_velocity_hook;
        mem::MidHook g_sway_acceleration_hook;
        mem::MidHook g_fx_hook;
        mem::MidHook g_wheel_fx_hook;
#pragma clang diagnostic pop

        // Tracked vehicles by race vehicle component, and scratch space for iterating them.
        auto vehicles() -> std::unordered_map<std::uintptr_t, TrackedVehicle> & {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
            static std::unordered_map<std::uintptr_t, TrackedVehicle> instance;
#pragma clang diagnostic pop
            return instance;
        }

        auto scratch_keys() -> std::vector<std::uintptr_t> & {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
            static std::vector<std::uintptr_t> instance;
#pragma clang diagnostic pop
            return instance;
        }

        int           g_ticks      = 0;     ///< Sim ticks since the last camera update.
        std::uint32_t g_tick_count = 0;     ///< Sim ticks so far; wraps.
        bool          g_was_active = false; ///< Interpolation ran on the last camera update.

        // Set once any VehicleInterpolation callback faulted: interpolation stops for the session.
        std::atomic<bool> g_dead {false};
        bool              g_restored_dead = false; ///< BeforeTick put the poses back since.

        // Trace of frames that make the drawn car step back: several ticks in one frame, or the
        // interpolation factor going back without a tick. Main thread only.
        float                                 g_prev_factor = 0.0F;
        std::chrono::steady_clock::time_point g_prev_frame {};
        std::chrono::steady_clock::time_point g_last_trace {};

        // Frame pacing over the current second, for the once-a-second trace line.
        struct FrameStats {
            std::chrono::steady_clock::time_point start;
            int                                   frames {};
            int                                   ticks {};
            int                                   most_ticks {};
            double                                worst_ms {};
        };
        FrameStats g_frame_stats;

        auto tracing() -> bool {
            auto &reg = registry();
            return reg.enabled<TraceHook>() && reg.config<TraceHook>().trace.get();
        }

        // Frame recorder for the player's vehicle (the one the HUD sway follows): the last
        // k_record_frames frames, written to the log when F10 is pressed while tracing.
        constexpr std::size_t k_record_frames = 600;

        struct FrameRecord {
            double               ms {};
            float                factor {};
            int                  ticks {};
            bool                 snapped {};
            std::array<float, 3> sim {};
            std::array<float, 3> prev {};
            std::array<float, 3> shown {};
            float                camera_drift {-1.0F}; ///< Root moved off `shown` before cameras.
        };

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        std::array<FrameRecord, k_record_frames> g_records {};
        std::chrono::steady_clock::time_point    g_record_epoch = std::chrono::steady_clock::now();
#pragma clang diagnostic pop
        std::size_t    g_record_next   = 0;
        std::size_t    g_record_count  = 0;
        std::uintptr_t g_player_entity = 0;
        bool           g_dump_key_down = false;

        auto xyz(const LinearTransform &t) -> std::array<float, 3> {
            return {t.trans.at(0), t.trans.at(1), t.trans.at(2)};
        }

        void record_player(int ticks, float factor) {
            const TrackedVehicle *v = nullptr;
            for (const auto &[component, vehicle] : vehicles()) {
                if (vehicle.entity == g_player_entity) {
                    v = &vehicle;
                }
            }
            if (v == nullptr) {
                return;
            }
            g_records.at(g_record_next) = FrameRecord {
                .ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() -
                                                                g_record_epoch)
                          .count(),
                .factor       = factor,
                .ticks        = ticks,
                .snapped      = v->snapped,
                .sim          = xyz(v->pose.sim()),
                .prev         = xyz(v->pose.prev()),
                .shown        = xyz(v->shown),
                .camera_drift = -1.0F,
            };
            g_record_next  = (g_record_next + 1) % k_record_frames;
            g_record_count = std::min(g_record_count + 1, k_record_frames);
        }

        void dump_records() {
            logger::get()->info("[Trace] frame dump: last {} frames of vehicle {:#x}",
                                g_record_count,
                                g_player_entity);
            for (std::size_t i = 0; i < g_record_count; ++i) {
                const auto &r = g_records.at(
                    (g_record_next + k_record_frames - g_record_count + i) % k_record_frames);
                logger::get()->info(
                    "[Trace] f {:.1f} t={} k={:.3f} snap={} sim=({:.2f},{:.2f},{:.2f}) "
                    "prev=({:.2f},{:.2f},{:.2f}) shown=({:.2f},{:.2f},{:.2f}) drift={:.3f}",
                    r.ms,
                    r.ticks,
                    r.factor,
                    r.snapped ? 1 : 0,
                    r.sim.at(0),
                    r.sim.at(1),
                    r.sim.at(2),
                    r.prev.at(0),
                    r.prev.at(1),
                    r.prev.at(2),
                    r.shown.at(0),
                    r.shown.at(1),
                    r.shown.at(2),
                    r.camera_drift);
            }
            g_record_count = 0;
            dump_camera_events();
        }

        void poll_dump_key() {
            const bool down = (static_cast<unsigned>(GetAsyncKeyState(VK_F10)) & 0x8000U) != 0;
            if (down && !g_dump_key_down) {
                dump_records();
            }
            g_dump_key_down = down;
        }

        // Once a second while tracing, logs the frames and ticks of that second against the
        // ticks the simulation's rate calls for: fewer means the game ran slow, the engine
        // running at most one tick per frame in single player.
        void summarize_frames(std::chrono::steady_clock::time_point now,
                              double                                frame_ms,
                              int                                   ticks) {
            auto &stats = g_frame_stats;
            ++stats.frames;
            stats.ticks += ticks;
            stats.most_ticks     = std::max(stats.most_ticks, ticks);
            stats.worst_ms       = std::max(stats.worst_ms, frame_ms);
            const double elapsed = std::chrono::duration<double>(now - stats.start).count();
            if (elapsed < 1.0) {
                return;
            }
            if (tracing() && stats.frames > 1) {
                logger::get()->info("[Trace] pacing: {} frames, {} ticks of {:.0f} due, at most {} "
                                    "a frame, worst frame {:.1f}ms",
                                    stats.frames,
                                    stats.ticks,
                                    elapsed / static_cast<double>(sim_tick_length()),
                                    stats.most_ticks,
                                    stats.worst_ms);
            }
            stats = FrameStats {.start = now};
        }

        void trace_frame(int ticks, float factor) {
            const auto now = std::chrono::steady_clock::now();
            const auto dt  = std::chrono::duration<double, std::milli>(now - g_prev_frame).count();
            const bool odd = ticks >= 2 || (ticks == 0 && factor < g_prev_factor - 0.02F);
            if (odd && tracing() && now - g_last_trace >= std::chrono::milliseconds(100)) {
                g_last_trace = now;
                logger::get()->info(
                    "[Trace] interp frame dt={:.2f}ms ticks={} factor={:.3f} prev={:.3f}",
                    dt,
                    ticks,
                    factor,
                    g_prev_factor);
            }
            g_prev_factor = factor;
            g_prev_frame  = now;
            summarize_frames(now, dt, ticks);
        }

        auto rvc(std::uintptr_t component) -> fb::ClientRaceVehicleComponent & {
            return *mem::start_lifetime_as<fb::ClientRaceVehicleComponent>(component);
        }

        auto vehicle_entity(std::uintptr_t entity) -> const fb::ClientRaceVehicleEntity & {
            return *mem::start_lifetime_as<const fb::ClientRaceVehicleEntity>(entity);
        }

        auto root_slot(std::uintptr_t entity) -> std::uintptr_t {
            const fb::ComponentCollection *const coll =
                mem::start_lifetime_as<const fb::ComponentEntity>(entity)->Collection;
            const auto slot =
                std::uintptr_t {coll->EntryCount} + (4 * std::uintptr_t {coll->TransformCount}) + 1;
            return mem::address_of(coll) + (16 * slot);
        }

        auto read_root(std::uintptr_t entity) -> LinearTransform {
            return mem::read<LinearTransform>(root_slot(entity));
        }

        void write_root(std::uintptr_t entity, const LinearTransform &t) {
            const LinearTransform copy = t;
            g_set_transform(entity, &copy, 0);
        }

        auto read_cache(std::uintptr_t component) -> LinearTransform {
            return rvc(component).TransformCache;
        }

        // Records the velocity and acceleration a tick left on the vehicle, for the HUD sway.
        void record_motion(TrackedVehicle &v) {
            const auto &entity = vehicle_entity(v.entity);
            void *const body   = entity.Body;
            if (g_get_velocity != nullptr && body != nullptr) {
                v.velocity.on_tick(*g_get_velocity(body));
            }
            const Vector4 acceleration = entity.Acceleration;
            v.acceleration.on_tick(acceleration);
        }

        // Records the state the latest sim tick left on the vehicle, noting whether it jumped.
        void record_tick(std::uintptr_t component, TrackedVehicle &v) {
            const LinearTransform root = read_root(v.entity);
            v.snapped = v.snapped || (v.pose.valid() && is_teleport(v.pose.sim(), root));
            v.pose.on_tick(root);
            v.cache_pose.on_tick(read_cache(component));
            record_motion(v);
        }

        // The cache is a plain field the vehicle UI reads every frame to place its markers.
        void write_cache(std::uintptr_t component, const LinearTransform &t) {
            rvc(component).TransformCache = t;
        }

        void write_property(fb::TransformPropertyWriter &writer, const LinearTransform &t) {
            const LinearTransform copy = t;
            g_set_property(&writer, &copy);
        }

        // Whether `component` and `entity` still point at each other, i.e. the vehicle is alive.
        auto linked(std::uintptr_t component, std::uintptr_t entity) -> bool {
            const fb::ComponentCollection *const coll =
                mem::start_lifetime_as<const fb::Component>(component)->Collection;
            return coll != nullptr && mem::address_of(coll->Owner) == entity &&
                   mem::address_of(vehicle_entity(entity).Component) == component;
        }

        auto active() -> bool {
            auto &reg = registry();
            return !g_dead.load(std::memory_order_relaxed) &&
                   reg.enabled<VehicleInterpolationHook>() &&
                   reg.config<VehicleInterpolationHook>().interpolate.get() &&
                   reg.enabled<SettingsOverrideHook>() &&
                   reg.config<SettingsOverrideHook>().unlock.get();
        }

        // Applies `fn(component, vehicle)` to every tracked vehicle that is still alive, dropping
        // the rest. Iterates a snapshot because setTransform may re-enter and erase entries.
        template<typename Fn>
        void for_each_vehicle(const Fn &fn) {
            auto &all  = vehicles();
            auto &keys = scratch_keys();
            keys.clear();
            for (const auto &[component, vehicle] : all) {
                keys.push_back(component);
            }
            for (const auto component : keys) {
                const auto it = all.find(component);
                if (it == all.end()) {
                    continue;
                }
                if (!linked(component, it->second.entity)) {
                    all.erase(it);
                    continue;
                }
                fn(component, it->second);
            }
        }

        // Publishes `body` to the vehicle's lights, dropping any that no longer belong to it.
        void
            write_lights(std::uintptr_t component, TrackedVehicle &v, const LinearTransform &body) {
            std::erase_if(v.lights, [component](std::uintptr_t light) -> bool {
                const auto &object =
                    *mem::start_lifetime_as<const fb::ClientRaceLightComponent>(light);
                return mem::address_of(object.vtable) != g_light_vtable ||
                       mem::address_of(object.VehicleComponent) != component;
            });
            for (const std::uintptr_t light : v.lights) {
                write_property(
                    mem::start_lifetime_as<fb::ClientRaceLightComponent>(light)->BodyProperty,
                    body);
            }
        }

        auto read_aero(std::uintptr_t aero) -> AeroValues {
            return mem::start_lifetime_as<const fb::ClientAnimationComponent>(aero)->Values;
        }

        // Publishes each of the vehicle's active aero values `t` of the way from before its latest
        // tick to after it, dropping components that no longer belong to the vehicle. A component
        // the latest tick did not update shows its values as they are. Unchanged values are not
        // published again.
        void write_aero(std::uintptr_t component, TrackedVehicle &v, float t) {
            std::erase_if(v.aero, [component](const TrackedAero &aero) -> bool {
                const auto &object =
                    *mem::start_lifetime_as<const fb::ClientAnimationComponent>(aero.component);
                return mem::address_of(object.vtable) != g_aero_vtable ||
                       mem::address_of(object.VehicleComponent) != component;
            });
            for (TrackedAero &aero : v.aero) {
                const AeroValues latest = read_aero(aero.component);
                if (v.snapped) {
                    // Hold the latest values for the rest of the tick, not only this frame.
                    aero.prev = latest;
                }
                const float blend = aero.tick == g_tick_count ? t : 1.0F;
                auto       &writers =
                    mem::start_lifetime_as<fb::ClientAnimationComponent>(aero.component)->Writers;
                // Writer `i` publishes value `i`.
                for (std::size_t i = 0; i < latest.size(); ++i) {
                    const float              value  = lerp(aero.prev.at(i), latest.at(i), blend);
                    fb::FloatPropertyWriter &writer = writers.at(i);
                    if (std::bit_cast<std::uint32_t>(writer.Value) !=
                        std::bit_cast<std::uint32_t>(value)) {
                        g_set_float(&writer, &value);
                    }
                }
            }
        }

        /// An effect group to place again this frame from the drawn pose.
        struct FxWork {
            std::uintptr_t  group {};
            std::uintptr_t  component {};
            LinearTransform body;
        };

        auto fx_work() -> std::vector<FxWork> & {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
            static std::vector<FxWork> instance;
#pragma clang diagnostic pop
            return instance;
        }

        /// More effect groups than a component has; a longer list is not one.
        constexpr std::uintptr_t k_max_fx_groups = 64;

        // Whether `group` is still one of its FX component's effect groups.
        auto fx_group_live(std::uintptr_t component, std::uintptr_t group) -> bool {
            constexpr auto k_entry_size = sizeof(fb::FxEffectGroupEntry);
            const auto    &fx    = *mem::start_lifetime_as<const fb::ClientFxComponent>(component);
            const auto     begin = mem::address_of(fx.GroupsBegin);
            const auto     end   = mem::address_of(fx.GroupsEnd);
            if (end < begin || end - begin > k_max_fx_groups * k_entry_size) {
                return false;
            }
            for (auto entry = begin; entry < end; entry += k_entry_size) {
                if (mem::address_of(
                        mem::start_lifetime_as<const fb::FxEffectGroupEntry>(entry)->Group) ==
                    group) {
                    return true;
                }
            }
            return false;
        }

        // Queues the effect groups the latest ticks of the vehicle whose race vehicle component is
        // `vehicle` placed, unless culled, to be placed from `body`. After a frame with ticks, the
        // groups those ticks placed become the ones to follow. A group is only used while its FX
        // component is alive, still belongs to the vehicle and still lists it.
        void queue_effects(std::uintptr_t         vehicle,
                           TrackedVehicle        &v,
                           bool                   ticked,
                           const LinearTransform &body) {
            if (ticked) {
                v.fx_groups.swap(v.fx_pending);
                v.fx_pending.clear();
            }
            for (const TrackedFxGroup &fx : v.fx_groups) {
                const auto &object =
                    *mem::start_lifetime_as<const fb::ClientFxComponent>(fx.component);
                if (mem::address_of(object.vtable) == fx.vtable &&
                    mem::address_of(object.VehicleComponent) == vehicle &&
                    fx_group_live(fx.component, fx.group)) {
                    fx_work().push_back(
                        {.group = fx.group, .component = fx.component, .body = body});
                }
            }
        }

        // Has the game place every queued effect group's emitters from the drawn pose: puts that
        // into the group's copy of the vehicle root, runs the group update, and puts the tick's
        // copy back. Effects the tick started are already running, so the update only moves them.
        void replay_effects() {
            for (const FxWork &work : fx_work()) {
                auto &root = mem::start_lifetime_as<fb::ClientFxComponent>(work.component)->Root;
                const LinearTransform ticked = root;
                root                         = work.body;
                t_fx_replaying               = true;
                g_fx_group_update(work.group, 0);
                t_fx_replaying = false;
                root           = ticked;
            }
            fx_work().clear();
        }

        /// A wheel's effects to move this frame.
        struct WheelWork {
            std::uintptr_t  component {};
            std::size_t     wheel {};
            LinearTransform world;
        };

        auto wheel_work() -> std::vector<WheelWork> & {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
            static std::vector<WheelWork> instance;
#pragma clang diagnostic pop
            return instance;
        }

        // Queues the wheel effects the vehicle's latest ticks placed to be moved to the same spot
        // on the car drawn at `body`. After a frame with ticks, the ones those ticks placed become
        // the ones to follow.
        void queue_wheel_effects(std::uintptr_t         component,
                                 TrackedVehicle        &v,
                                 bool                   ticked,
                                 const LinearTransform &body) {
            if (ticked) {
                v.wheel_fx.swap(v.wheel_fx_pending);
                v.wheel_fx_pending.clear();
            }
            for (const TrackedWheelFx &fx : v.wheel_fx) {
                const auto &object =
                    *mem::start_lifetime_as<const fb::ClientFxComponent>(fx.component);
                if (mem::address_of(object.vtable) != fx.vtable ||
                    mem::address_of(object.VehicleComponent) != component) {
                    continue;
                }
                for (std::size_t wheel = 0; wheel < k_fx_wheel_count; ++wheel) {
                    if ((fx.placed & (1U << wheel)) != 0) {
                        wheel_work().push_back({
                            .component = fx.component,
                            .wheel     = wheel,
                            .world     = multiply(fx.local.at(wheel), body),
                        });
                    }
                }
            }
        }

        // Moves every queued wheel's effects, as the tick that placed them did: its contact
        // effects, and its volume effect while it has one.
        void replay_wheel_effects() {
            auto &work_list = wheel_work();
            if (work_list.empty()) {
                return;
            }
            const auto manager = mem::read<std::uintptr_t>(g_effect_manager);
            if (manager == 0) {
                work_list.clear();
                return;
            }
            for (const WheelWork &work : work_list) {
                const fb::FxWheelState &state =
                    mem::start_lifetime_as<const fb::ClientFxComponent>(work.component)
                        ->WheelStates.at(work.wheel);
                for (const std::uint32_t handle : state.Handles) {
                    g_set_effect_transform(manager, handle, &work.world);
                }
                if (state.Volume != nullptr) {
                    g_set_effect_transform(manager, state.VolumeHandle, &work.world);
                }
            }
            work_list.clear();
        }

        void restore_all() {
            for_each_vehicle([](std::uintptr_t component, TrackedVehicle &v) -> void {
                if (v.overwritten) {
                    write_root(v.entity, v.pose.sim());
                    write_property(rvc(component).BodyProperty, v.pose.sim());
                    write_property(rvc(component).TransformProperty, v.cache_pose.sim());
                    write_cache(component, v.cache_pose.sim());
                    v.overwritten = false;
                }
            });
        }

        // Every VehicleInterpolation callback: opens its CallbackScope first thing, and after a
        // fault stops interpolating for good. Game code is left alone here, where a second fault
        // would not be caught: the next BeforeTick or FrameStart puts the simulated poses back.
        struct VehicleCallback {
            static void on_fault() {
                g_dead.store(true, std::memory_order_relaxed);
                t_fx_replaying = false;
                release_after_fault();
            }
        };

        // ClientRaceVehicleComponent::onPostPhysicsUpdateSync entry, once per tick per vehicle.
        struct RegisterVehicle : VehicleCallback {
            [[maybe_unused]] static constexpr std::string_view name = "VehicleInterpolation";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const CallbackScope                                         scope;
                const std::uintptr_t                                        component = regs.rcx;
                const std::scoped_lock<CallbackMutex<std::recursive_mutex>> lock(g_mutex);
                if (vehicles().contains(component)) {
                    return;
                }
                const fb::ComponentCollection *const coll =
                    mem::start_lifetime_as<const fb::Component>(component)->Collection;
                if (coll == nullptr) {
                    return;
                }
                const auto entity = mem::address_of(coll->Owner);
                if (entity != 0 && linked(component, entity)) {
                    vehicles().emplace(component,
                                       TrackedVehicle {
                                           .entity           = entity,
                                           .pose             = {},
                                           .cache_pose       = {},
                                           .shown            = {},
                                           .velocity         = {},
                                           .acceleration     = {},
                                           .velocity_now     = {},
                                           .acceleration_now = {},
                                           .overwritten      = false,
                                           .snapped          = false,
                                           .lights           = {},
                                           .aero             = {},
                                           .fx_groups        = {},
                                           .fx_pending       = {},
                                           .wheel_fx         = {},
                                           .wheel_fx_pending = {},
                                       });
                }
            }
        };

        // ClientRaceVehicleComponent destructor entry.
        struct ForgetVehicle : VehicleCallback {
            [[maybe_unused]] static constexpr std::string_view name = "VehicleInterpolation";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const CallbackScope                                         scope;
                const std::scoped_lock<CallbackMutex<std::recursive_mutex>> lock(g_mutex);
                // The player's car is looked up by entity: forget it, or the camera cuts would
                // anchor to a car that is gone.
                const auto found = vehicles().find(regs.rcx);
                if (found != vehicles().end()) {
                    if (found->second.entity == g_player_entity) {
                        g_player_entity = 0;
                    }
                    vehicles().erase(found);
                }
            }
        };

        // Client tick entry: the tick must start from, and only ever see, simulated poses.
        struct BeforeTick : VehicleCallback {
            [[maybe_unused]] static constexpr std::string_view name = "VehicleInterpolation";

            [[maybe_unused]] static void operator()(mem::Registers & /*regs*/) {
                const CallbackScope                                         scope;
                const std::scoped_lock<CallbackMutex<std::recursive_mutex>> lock(g_mutex);
                if (g_dead.load(std::memory_order_relaxed)) {
                    // Interpolation stopped: the ticks start from simulated poses from now on.
                    if (!std::exchange(g_restored_dead, true)) {
                        restore_all();
                    }
                    return;
                }
                restore_all();
                // A frame can run several ticks, and each one advances the history so that the
                // frame blends from the second-to-last tick rather than from the last frame's.
                // The roots now hold what the previous tick of this frame left; FrameStart
                // records the last tick.
                if (g_ticks > 0 && active()) {
                    for_each_vehicle([](std::uintptr_t component, TrackedVehicle &v) -> void {
                        if (v.pose.valid()) {
                            record_tick(component, v);
                        }
                    });
                }
                ++g_ticks;
                ++g_tick_count;
            }
        };

        /// Client update stack slot holding this frame's interpolation factor at the hooked
        /// `movss xmm7, [rbp-31h]`.
        constexpr std::uintptr_t k_frame_factor_slot = 0x31;

        // Client update, once this frame's ticks have run and its interpolation factor is known,
        // before the frame-interpolation pass, the PostFrame pass (UI) and the cameras.
        struct FrameStart : VehicleCallback {
            [[maybe_unused]] static constexpr std::string_view name = "VehicleInterpolation";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const CallbackScope scope;
                const auto          factor = mem::read<float>(regs.rbp - k_frame_factor_slot);
                // Outside the lock: the effect replays run game code.
                if (!draw_vehicles(factor)) {
                    return;
                }
                replay_effects();
                replay_wheel_effects();
            }

            // Writes every vehicle's pose for this frame; false while interpolation is off.
            static auto draw_vehicles(float factor) -> bool {
                const std::scoped_lock<CallbackMutex<std::recursive_mutex>> lock(g_mutex);
                if (!active()) {
                    if (g_was_active) {
                        restore_all();
                        for_each_vehicle([](std::uintptr_t component, TrackedVehicle &v) -> void {
                            if (g_aero_vtable != 0) {
                                write_aero(component, v, 1.0F);
                            }
                            v.aero.clear();
                            v.pose.reset();
                            v.cache_pose.reset();
                            v.velocity.reset();
                            v.acceleration.reset();
                            v.fx_groups.clear();
                            v.fx_pending.clear();
                            v.wheel_fx.clear();
                            v.wheel_fx_pending.clear();
                        });
                        g_was_active = false;
                    }
                    g_ticks = 0;
                    return false;
                }
                g_was_active      = true;
                const int  ticks  = std::exchange(g_ticks, 0);
                const bool ticked = ticks > 0;
                trace_frame(ticks, factor);
                for_each_vehicle(
                    [ticked, factor](std::uintptr_t component, TrackedVehicle &v) -> void {
                        if (ticked || !v.pose.valid()) {
                            record_tick(component, v);
                        }
                        v.velocity_now             = v.velocity.frame(factor);
                        v.acceleration_now         = v.acceleration.frame(factor);
                        const LinearTransform body = v.pose.frame(factor);
                        write_root(v.entity, body);
                        v.shown = body;
                        write_property(rvc(component).BodyProperty, body);
                        write_lights(component, v, body);
                        if (g_aero_vtable != 0) {
                            write_aero(component, v, v.snapped ? 1.0F : factor);
                        }
                        if (g_fx_group_update != nullptr) {
                            queue_effects(component, v, ticked, body);
                        }
                        if (g_set_effect_transform != nullptr) {
                            queue_wheel_effects(component, v, ticked, body);
                        }
                        const LinearTransform transform = v.cache_pose.frame(factor);
                        write_property(rvc(component).TransformProperty, transform);
                        write_cache(component, transform);
                        v.overwritten = true;
                    });
                if (tracing()) {
                    record_player(ticks, factor);
                    poll_dump_key();
                }
                for (auto &[component, vehicle] : vehicles()) {
                    vehicle.snapped = false;
                }
                return true;
            }
        };

        // The vehicle whose entity is `entity`, or null. Callers hold g_mutex.
        auto find_by_entity(std::uintptr_t entity) -> TrackedVehicle * {
            for (auto &[component, vehicle] : vehicles()) {
                if (vehicle.entity == entity) {
                    return &vehicle;
                }
            }
            return nullptr;
        }

        // FX component's update of one effect group, group in rcx and its culled flag in dl, run
        // once per tick per group: notes the groups it places under their vehicle.
        struct NoteFxGroup : VehicleCallback {
            [[maybe_unused]] static constexpr std::string_view name = "VehicleInterpolation";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const CallbackScope scope;
                if (t_fx_replaying || (regs.rdx & 0xFFU) != 0) {
                    return;
                }
                const auto component = mem::address_of(
                    mem::start_lifetime_as<const fb::FxEffectGroup>(regs.rcx)->Component);
                if (component == 0) {
                    return;
                }
                const std::scoped_lock<CallbackMutex<std::recursive_mutex>> lock(g_mutex);
                if (!active()) {
                    return;
                }
                const auto &fx = *mem::start_lifetime_as<const fb::ClientFxComponent>(component);
                const auto  vehicle = mem::address_of(fx.VehicleComponent);
                const auto  it      = vehicles().find(vehicle);
                if (tracing()) {
                    static std::array<bool, 2> logged {};
                    const bool                 tracked = it != vehicles().end();
                    if (!std::exchange(logged.at(tracked ? 1 : 0), true)) {
                        logger::get()->info("[Trace] fx group {:#x} component {:#x} vehicle {:#x} "
                                            "tracked={}",
                                            regs.rcx,
                                            component,
                                            vehicle,
                                            tracked ? 1 : 0);
                    }
                }
                if (it != vehicles().end() &&
                    std::ranges::find(it->second.fx_pending, regs.rcx, &TrackedFxGroup::group) ==
                        it->second.fx_pending.end()) {
                    it->second.fx_pending.push_back({
                        .group     = regs.rcx,
                        .component = component,
                        .vtable    = mem::address_of(fx.vtable),
                    });
                }
            }
        };

        /// Wheel effect update stack slots at the hooked `lea rdx, [rdi+50h]`: the FX component
        /// (above `rsp`) and the transform the wheel's effects were placed from (below `rbp`).
        constexpr std::uintptr_t k_wheel_fx_component_slot = 0x60;
        constexpr std::uintptr_t k_wheel_fx_transform_slot = 0x50;

        // FX component's wheel effect update, once a wheel's effects were placed, once per tick
        // per wheel: notes where on the vehicle they were placed.
        struct NoteWheelFx : VehicleCallback {
            [[maybe_unused]] static constexpr std::string_view name = "VehicleInterpolation";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const CallbackScope scope;

                const auto component =
                    mem::read<std::uintptr_t>(regs.rsp + k_wheel_fx_component_slot);
                const auto &fx    = *mem::start_lifetime_as<const fb::ClientFxComponent>(component);
                const auto  first = mem::address_of(fx.WheelStates.data());
                if (regs.rdi < first) {
                    return;
                }
                const auto offset = regs.rdi - first;
                const auto wheel  = offset / sizeof(fb::FxWheelState);
                if (offset % sizeof(fb::FxWheelState) != 0 || wheel >= k_fx_wheel_count) {
                    return;
                }
                const std::scoped_lock<CallbackMutex<std::recursive_mutex>> lock(g_mutex);
                if (!active()) {
                    return;
                }
                const auto vehicle = mem::address_of(fx.VehicleComponent);
                const auto it      = vehicles().find(vehicle);
                if (tracing()) {
                    static std::array<bool, 2> logged {};
                    const bool                 tracked = it != vehicles().end();
                    if (!std::exchange(logged.at(tracked ? 1 : 0), true)) {
                        logger::get()->info("[Trace] wheel fx component {:#x} vehicle {:#x} "
                                            "tracked={}",
                                            component,
                                            vehicle,
                                            tracked ? 1 : 0);
                    }
                }
                if (it == vehicles().end()) {
                    return;
                }
                const auto placed =
                    mem::read<LinearTransform>(regs.rbp - k_wheel_fx_transform_slot);
                const LinearTransform root    = fx.Root;
                auto                 &pending = it->second.wheel_fx_pending;
                auto found = std::ranges::find(pending, component, &TrackedWheelFx::component);
                if (found == pending.end()) {
                    found = pending.insert(pending.end(),
                                           TrackedWheelFx {
                                               .component = component,
                                               .vtable    = mem::address_of(fx.vtable),
                                               .local     = {},
                                               .placed    = 0,
                                           });
                }
                found->local.at(wheel) = relative(placed, root);
                found->placed          = static_cast<std::uint8_t>(found->placed | (1U << wheel));
            }
        };

        // HUD sway update, right after it got the vehicle's velocity pointer (rax), vehicle
        // entity in rdi: point it at a copy of this frame's blended velocity instead. The game
        // reads it after the lock is gone, when the vehicle's entry may already be erased, and
        // with aligned loads.
        struct SwayVelocity : VehicleCallback {
            [[maybe_unused]] static constexpr std::string_view name = "VehicleInterpolation";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const CallbackScope scope;
                if (g_dead.load(std::memory_order_relaxed)) {
                    return;
                }
                alignas(16) static Vector4                                  velocity {};
                const std::scoped_lock<CallbackMutex<std::recursive_mutex>> lock(g_mutex);
                g_player_entity               = regs.rdi;
                const TrackedVehicle *const v = find_by_entity(regs.rdi);
                if (v != nullptr && v->overwritten && v->velocity.valid()) {
                    velocity = v->velocity_now;
                    regs.rax = mem::address_of(&velocity);
                }
            }
        };

        // HUD sway update, right after it loaded the vehicle's acceleration into xmm3.
        struct SwayAcceleration : VehicleCallback {
            [[maybe_unused]] static constexpr std::string_view name = "VehicleInterpolation";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const CallbackScope scope;
                if (g_dead.load(std::memory_order_relaxed)) {
                    return;
                }
                const std::scoped_lock<CallbackMutex<std::recursive_mutex>> lock(g_mutex);
                const TrackedVehicle *const v = find_by_entity(regs.rdi);
                if (v != nullptr && v->overwritten && v->acceleration.valid()) {
                    std::ranges::copy(v->acceleration_now.xyzw, std::begin(regs.xmm3.f32));
                }
            }
        };

        // Writes the root this frame's FrameStart chose back over whatever replaced it.
        void reassert_root(std::uintptr_t component) {
            const auto it = vehicles().find(component);
            if (it != vehicles().end() && it->second.overwritten &&
                linked(component, it->second.entity)) {
                write_root(it->second.entity, it->second.shown);
            }
        }

        // ClientRaceVehicleComponent::onFrameInterpolationUpdate, right after it reset the entity
        // root to the raw physics pose; component in rbx.
        struct AfterRootReset : VehicleCallback {
            [[maybe_unused]] static constexpr std::string_view name = "VehicleInterpolation";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const CallbackScope scope;
                if (g_dead.load(std::memory_order_relaxed)) {
                    return;
                }
                const std::scoped_lock<CallbackMutex<std::recursive_mutex>> lock(g_mutex);
                reassert_root(regs.rbx);
            }
        };

        // ClientCameraViewManager::postFrameUpdate entry: the cameras read the roots next.
        struct BeforeCameras : VehicleCallback {
            [[maybe_unused]] static constexpr std::string_view name = "VehicleInterpolation";

            [[maybe_unused]] static void operator()(mem::Registers & /*regs*/) {
                const CallbackScope scope;
                if (g_dead.load(std::memory_order_relaxed)) {
                    return;
                }
                const std::scoped_lock<CallbackMutex<std::recursive_mutex>> lock(g_mutex);
                for_each_vehicle([](std::uintptr_t component, TrackedVehicle &v) -> void {
                    if (v.entity == g_player_entity && v.overwritten && g_record_count > 0) {
                        const auto now = xyz(read_root(v.entity));
                        const auto was = xyz(v.shown);
                        g_records.at((g_record_next + k_record_frames - 1) % k_record_frames)
                            .camera_drift = std::hypot(now.at(0) - was.at(0),
                                                       now.at(1) - was.at(1),
                                                       now.at(2) - was.at(2));
                    }
                    reassert_root(component);
                });
            }
        };

        // What light_post_physics does after the game's update, under the SEH guard as a mid hook
        // callback would be: a fault stops interpolating, as it does for the other callbacks.
        struct NoteLight : VehicleCallback {
            [[maybe_unused]] static constexpr std::string_view name = "VehicleInterpolation";

            [[maybe_unused]] static void operator()(std::uintptr_t light) {
                const CallbackScope                                         scope;
                const std::scoped_lock<CallbackMutex<std::recursive_mutex>> lock(g_mutex);
                if (!active()) {
                    return;
                }
                const auto it = vehicles().find(mem::address_of(
                    mem::start_lifetime_as<const fb::ClientRaceLightComponent>(light)
                        ->VehicleComponent));
                if (it != vehicles().end() &&
                    std::ranges::find(it->second.lights, light) == it->second.lights.end()) {
                    it->second.lights.push_back(light);
                }
            }
        };

        // Light component's post-physics update, once per sim tick: runs the game's, then notes
        // the light under its vehicle so that every frame FrameStart publishes the drawn pose over
        // the simulated one this just published. The game's update runs outside the guard, so a
        // fault in it stays the game's own.
        void
            light_post_physics(fb::ClientRaceLightComponent *const light, void *const update_info) {
            g_light_update(light, update_info);
            std::ignore = diagnostics::guarded_call<NoteLight>(mem::address_of(light));
        }

        // Wraps the light component's post-physics update with the function above, after checking
        // the slot still holds the update this was written against (`push rbp; push rbx; push
        // rdi`).
        void patch_light_component(std::uintptr_t vtable_ref) {
            const auto        vtable = mem::insn::read_rel(vtable_ref + 3);
            const LightUpdate update =
                mem::start_lifetime_as<const fb::ClientRaceLightComponentVtable>(vtable)
                    ->OnPostPhysicsUpdateSync;
            const auto     original   = mem::address_of(update);
            constexpr auto k_prologue = std::to_array<std::uint8_t>({0x40, 0x55, 0x53, 0x57});
            if (!std::ranges::equal(mem::span_at<const std::uint8_t>(original, k_prologue.size()),
                                    k_prologue)) {
                logger::get()->warn("NFSRivals VehicleInterpolationHook: light component vtable "
                                    "0x{:X} is not as expected, headlights left at the tick rate",
                                    vtable);
                return;
            }
            g_light_update            = update;
            g_light_vtable            = vtable;
            const LightUpdate wrapper = &light_post_physics;
            if (!mem::write(vtable + offsetof(fb::ClientRaceLightComponentVtable,
                                              OnPostPhysicsUpdateSync),
                            wrapper)) {
                g_light_vtable = 0;
                logger::get()->warn("NFSRivals VehicleInterpolationHook: could not patch the light "
                                    "component vtable, headlights left at the tick rate");
            }
        }

        // The values an aero component starts a tick from.
        struct ReadAeroBefore : VehicleCallback {
            [[maybe_unused]] static constexpr std::string_view name = "VehicleInterpolation";

            [[maybe_unused]] static void operator()(std::uintptr_t aero, AeroValues *before) {
                const CallbackScope scope;
                *before = read_aero(aero);
            }
        };

        // What aero_update does after the game's update.
        struct NoteAero : VehicleCallback {
            [[maybe_unused]] static constexpr std::string_view name = "VehicleInterpolation";

            [[maybe_unused]] static void operator()(std::uintptr_t aero, const AeroValues *before) {
                const CallbackScope                                         scope;
                const std::scoped_lock<CallbackMutex<std::recursive_mutex>> lock(g_mutex);
                if (!active()) {
                    return;
                }
                const auto vehicle =
                    mem::address_of(mem::start_lifetime_as<const fb::ClientAnimationComponent>(aero)
                                        ->VehicleComponent);
                const auto it = vehicles().find(vehicle);
                if (tracing()) {
                    static std::array<bool, 2> logged {};
                    const bool                 tracked = it != vehicles().end();
                    if (!std::exchange(logged.at(tracked ? 1 : 0), true)) {
                        logger::get()->info("[Trace] aero component {:#x} vehicle {:#x} tracked={}",
                                            aero,
                                            vehicle,
                                            tracked ? 1 : 0);
                    }
                }
                if (it != vehicles().end()) {
                    auto      &list  = it->second.aero;
                    const auto found = std::ranges::find(list, aero, &TrackedAero::component);
                    if (found == list.end()) {
                        list.push_back({.component = aero, .prev = *before, .tick = g_tick_count});
                    } else {
                        found->prev = *before;
                        found->tick = g_tick_count;
                    }
                }
            }
        };

        // Active aero component's per-tick update: runs the game's, then notes the component under
        // its vehicle with the values it started from, so that every frame FrameStart publishes
        // values between those and the ones this tick reached. The game's update runs outside the
        // guard, so a fault in it stays the game's own; if reading the starting values faulted
        // there is nothing to note.
        auto aero_update(fb::ClientAnimationComponent *const aero, void *const update_info)
            -> std::uint64_t {
            AeroValues first {};
            const bool read =
                diagnostics::guarded_call<ReadAeroBefore>(mem::address_of(aero), &first);
            const auto result = g_aero_update(aero, update_info);
            if (read) {
                std::ignore = diagnostics::guarded_call<NoteAero>(mem::address_of(aero), &first);
            }
            return result;
        }

        // Wraps the active aero component's per-tick update with the function above, after
        // checking the slot still holds the update this was written against (`mov rax, rsp;
        // mov [rax+8], rbx`).
        void patch_aero_component(std::uintptr_t vtable_ref) {
            const auto       vtable = mem::insn::read_rel(vtable_ref + 3);
            const AeroUpdate update =
                mem::start_lifetime_as<const fb::ClientAnimationComponentVtable>(vtable)->Update;
            const auto     original = mem::address_of(update);
            constexpr auto k_prologue =
                std::to_array<std::uint8_t>({0x48, 0x8B, 0xC4, 0x48, 0x89, 0x58, 0x08});
            if (!std::ranges::equal(mem::span_at<const std::uint8_t>(original, k_prologue.size()),
                                    k_prologue)) {
                logger::get()->warn("NFSRivals VehicleInterpolationHook: active aero vtable 0x{:X} "
                                    "is not as expected, aero left at the tick rate",
                                    vtable);
                return;
            }
            g_aero_update            = update;
            g_aero_vtable            = vtable;
            const AeroUpdate wrapper = &aero_update;
            if (!mem::write(vtable + offsetof(fb::ClientAnimationComponentVtable, Update),
                            wrapper)) {
                g_aero_vtable = 0;
                logger::get()->warn(
                    "NFSRivals VehicleInterpolationHook: could not patch the active "
                    "aero vtable, aero left at the tick rate");
            }
        }

        template<typename Functor>
        auto install_one(mem::MidHook &slot, std::uintptr_t addr) -> bool {
            auto result = mem::hook::make<Functor>(addr);
            if (!result) {
                logger::get()->error("NFSRivals VehicleInterpolationHook: 0x{:X}: {}",
                                     addr,
                                     result.error());
                return false;
            }
            slot = std::move(*result);
            return true;
        }
    } // namespace

    auto player_vehicle_step() -> std::optional<VehicleStep> {
        const std::scoped_lock<CallbackMutex<std::recursive_mutex>> lock(g_mutex);
        const TrackedVehicle *const v = active() ? find_by_entity(g_player_entity) : nullptr;
        if (v == nullptr || !v->pose.valid()) {
            return std::nullopt;
        }
        return VehicleStep {.latest = read_root(v->entity), .before = v->pose.sim()};
    }

    auto vehicles_interpolated() -> bool {
        return active();
    }
} // namespace games::nfs::rivals

namespace hooks {
    auto HookTraits<games::nfs::rivals::VehicleInterpolationHook>::install(const Addrs &addrs)
        -> bool {
        namespace nr = games::nfs::rivals;
        if (!nr::entry_matches(addrs.rvc_destructor.value(),
                               games::game_data<games::nfs::Rivals>::rvc_destructor_entry)) {
            logger::get()->error(
                "NFSRivals VehicleInterpolationHook: vehicle destructor entry not as expected");
            return false;
        }
        nr::g_set_transform =
            reinterpret_cast<nr::SetTransform>(addrs.entity_set_transform.value());
        nr::g_set_property =
            reinterpret_cast<nr::SetProperty>(addrs.transform_property_assign.value());

        // Lifetime hooks first, so no vehicle is tracked without a way to forget it. FrameStart,
        // which runs the replays, goes in last, once every pointer they use is set.
        if (!nr::install_one<nr::ForgetVehicle>(nr::g_forget_hook, addrs.rvc_destructor.value()) ||
            !nr::install_one<nr::RegisterVehicle>(nr::g_register_hook,
                                                  addrs.rvc_post_physics_update.value()) ||
            !nr::install_one<nr::BeforeTick>(nr::g_tick_hook, addrs.client_tick.value()) ||
            !nr::install_one<nr::AfterRootReset>(nr::g_reset_hook,
                                                 addrs.rvc_after_root_reset.value()) ||
            !nr::install_one<nr::BeforeCameras>(nr::g_camera_hook,
                                                addrs.camera_views_post_frame_update.value())) {
            nr::g_camera_hook.reset();
            nr::g_reset_hook.reset();
            nr::g_tick_hook.reset();
            nr::g_register_hook.reset();
            nr::g_forget_hook.reset();
            return false;
        }

        // The velocity getter is the call just before the sway's velocity site.
        if (addrs.hud_sway_velocity && addrs.hud_sway_acceleration) {
            const auto velocity_site = *addrs.hud_sway_velocity;
            nr::g_get_velocity =
                reinterpret_cast<nr::GetVelocity>(mem::insn::read_rel(velocity_site - 4));
            if (!nr::install_one<nr::SwayVelocity>(nr::g_sway_velocity_hook, velocity_site) ||
                !nr::install_one<nr::SwayAcceleration>(nr::g_sway_acceleration_hook,
                                                       *addrs.hud_sway_acceleration)) {
                nr::g_sway_acceleration_hook.reset();
                nr::g_sway_velocity_hook.reset();
                nr::g_get_velocity = nullptr;
                logger::get()->warn("NFSRivals VehicleInterpolationHook: HUD sway left "
                                    "unsmoothed, and camera cuts lose anchoring to the "
                                    "player's car");
            }
        } else {
            logger::get()->warn(
                "NFSRivals VehicleInterpolationHook: HUD sway sites not found, left "
                "unsmoothed, and camera cuts lose anchoring to the player's car");
        }
        if (addrs.fx_group_update) {
            nr::g_fx_group_update = reinterpret_cast<nr::FxGroupUpdate>(*addrs.fx_group_update);
            if (!nr::install_one<nr::NoteFxGroup>(nr::g_fx_hook, *addrs.fx_group_update)) {
                nr::g_fx_group_update = nullptr;
            }
        }
        if (nr::g_fx_group_update == nullptr) {
            logger::get()->warn("NFSRivals VehicleInterpolationHook: particle effect update not "
                                "found, effects left at the tick rate");
        }
        if (addrs.fx_wheel_placed && addrs.effect_set_transform_ref) {
            const auto ref       = *addrs.effect_set_transform_ref;
            nr::g_effect_manager = mem::insn::read_rel(ref + 3);
            nr::g_set_effect_transform =
                reinterpret_cast<nr::SetEffectTransform>(mem::insn::read_rel(ref + 7 + 1));
            if (!nr::install_one<nr::NoteWheelFx>(nr::g_wheel_fx_hook, *addrs.fx_wheel_placed)) {
                nr::g_set_effect_transform = nullptr;
                nr::g_effect_manager       = 0;
            }
        }
        if (nr::g_set_effect_transform == nullptr) {
            logger::get()->warn(
                "NFSRivals VehicleInterpolationHook: wheel effect update not found, "
                "tire smoke and sparks left at the tick rate");
        }
        if (addrs.light_component_vtable_ref) {
            nr::patch_light_component(*addrs.light_component_vtable_ref);
        } else {
            logger::get()->warn(
                "NFSRivals VehicleInterpolationHook: light component not found, headlights left at "
                "the tick rate");
        }
        if (addrs.aero_component_vtable_ref && addrs.float_property_assign_call) {
            nr::g_set_float = reinterpret_cast<nr::SetFloat>(
                mem::insn::read_rel(*addrs.float_property_assign_call + 1));
            nr::patch_aero_component(*addrs.aero_component_vtable_ref);
        } else {
            logger::get()->warn(
                "NFSRivals VehicleInterpolationHook: active aero not found, left at "
                "the tick rate");
        }
        if (!nr::install_one<nr::FrameStart>(nr::g_frame_hook, addrs.client_frame_factor.value())) {
            // Nothing draws between ticks. With no vehicle tracked, the light and aero wrappers
            // left in their vtables only run the game's update.
            nr::g_wheel_fx_hook.reset();
            nr::g_fx_hook.reset();
            nr::g_sway_acceleration_hook.reset();
            nr::g_sway_velocity_hook.reset();
            nr::g_camera_hook.reset();
            nr::g_reset_hook.reset();
            nr::g_tick_hook.reset();
            nr::g_register_hook.reset();
            nr::g_forget_hook.reset();
            const std::scoped_lock<diagnostics::CallbackMutex<std::recursive_mutex>> lock(
                nr::g_mutex);
            nr::vehicles().clear();
            return false;
        }
        logger::get()->info("NFSRivals VehicleInterpolationHook: installed (frame start at 0x{:X})",
                            addrs.client_frame_factor.value());
        return true;
    }
} // namespace hooks
