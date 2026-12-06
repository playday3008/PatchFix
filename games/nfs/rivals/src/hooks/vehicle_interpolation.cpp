#include "games/nfs/rivals/hooks/vehicle_interpolation.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <mutex>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <Windows.h>

#include "core/logger.hpp"

#include "core/mem/hook.hpp"
#include "core/mem/insn.hpp"
#include "core/mem/write.hpp"

#include "games/nfs/rivals/hooks/tick_camera.hpp"
#include "games/nfs/rivals/registry.hpp"
#include "games/nfs/rivals/transform_interp.hpp"

namespace games::nfs::rivals {
    namespace {
        /// `Entity::setTransform(entity, transform, notifyPhysics)`: writes the root slot, then
        /// updates the entity's components; a nonzero third argument also moves the Havok proxy.
        /// The transform is read with aligned loads.
        using SetTransform = void (*)(std::uintptr_t, const LinearTransform *, std::uintptr_t);

        /// `ProxyPropertyWriter<LinearTransform>::operator=(writer, value)`: stores the value and
        /// copies it into every connected field. The value is read with aligned loads.
        using SetProperty = void (*)(std::uintptr_t, const LinearTransform *);

        /// Getter for a physics body's linear velocity (a zero vector while the body is inactive).
        using GetVelocity = const Vector4 *(*)(std::uintptr_t);

        SetTransform g_set_transform = nullptr;
        SetProperty  g_set_property  = nullptr;
        GetVelocity  g_get_velocity  = nullptr;

        /// `ClientRaceLightComponent::onPostPhysicsUpdateSync(light, updateInfo)`.
        using LightUpdate = void (*)(std::uintptr_t, const void *);

        std::uintptr_t g_light_vtable = 0;       ///< Light component vtable, once patched.
        LightUpdate    g_light_update = nullptr; ///< The game's light update the slot held.

        /// Active aero component's per-tick update, `update(component, updateInfo)`.
        using AeroUpdate = std::uintptr_t (*)(std::uintptr_t, const void *);

        /// `ProxyPropertyWriter<float>::operator=(writer, value)`: stores the value and copies it
        /// into every connected field.
        using SetFloat = void (*)(std::uintptr_t, const float *);

        std::uintptr_t g_aero_vtable = 0;       ///< Active aero component vtable, once patched.
        AeroUpdate     g_aero_update = nullptr; ///< The game's aero update the slot held.
        SetFloat       g_set_float   = nullptr;

        using AeroValues = std::array<float, k_aero_value_count>;

        struct Aero {
            std::uintptr_t component {};
            AeroValues     prev {}; ///< Its values before the tick that last updated it.
            std::uint32_t  tick {}; ///< That tick, as counted by g_tick_count.
        };

        /// `ClientFxComponent` update of one effect group, `update(group, culled)`.
        using FxGroupUpdate = void (*)(std::uintptr_t, std::uintptr_t);

        FxGroupUpdate g_fx_group_update = nullptr;
        bool          g_fx_replaying    = false; ///< The plugin itself is running the update.

        struct Vehicle {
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
            std::vector<Aero>           aero;       ///< Its active aero components.
            std::vector<std::uintptr_t> fx_groups;  ///< Effect groups its latest ticks placed.
            std::vector<std::uintptr_t> fx_pending; ///< Effect groups this frame's ticks placed.
        };

        // Every callback runs on the client's main thread except possibly the destructor hook,
        // and setTransform can re-enter the destructor hook, hence a recursive mutex.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        std::recursive_mutex g_mutex;
        mem::MidHook         g_register_hook;
        mem::MidHook         g_forget_hook;
        mem::MidHook         g_tick_hook;
        mem::MidHook         g_camera_hook;
        mem::MidHook         g_frame_hook;
        mem::MidHook         g_reset_hook;
        mem::MidHook         g_sway_velocity_hook;
        mem::MidHook         g_sway_acceleration_hook;
        mem::MidHook         g_fx_hook;
#pragma clang diagnostic pop

        // Tracked vehicles by race vehicle component, and scratch space for iterating them.
        auto vehicles() -> std::unordered_map<std::uintptr_t, Vehicle> & {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
            static std::unordered_map<std::uintptr_t, Vehicle> instance;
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

        // Trace of frames that make the drawn car step back: several ticks in one frame, or the
        // interpolation factor going back without a tick. Main thread only.
        float                                 g_prev_factor = 0.0F;
        std::chrono::steady_clock::time_point g_prev_frame {};
        std::chrono::steady_clock::time_point g_last_trace {};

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
            const Vehicle *v = nullptr;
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
        }

        auto root_slot(std::uintptr_t entity) -> std::uintptr_t {
            const auto coll = mem::read<std::uintptr_t>(entity + k_entity_collection);
            const auto slot = std::uintptr_t {mem::read<std::uint8_t>(coll + 9)} +
                              (4 * std::uintptr_t {mem::read<std::uint8_t>(coll + 10)}) + 1;
            return coll + (16 * slot);
        }

        auto read_root(std::uintptr_t entity) -> LinearTransform {
            return mem::read<LinearTransform>(root_slot(entity));
        }

        void write_root(std::uintptr_t entity, const LinearTransform &t) {
            const LinearTransform copy = t;
            g_set_transform(entity, &copy, 0);
        }

        auto read_cache(std::uintptr_t component) -> LinearTransform {
            return mem::read<LinearTransform>(component + k_rvc_transform_cache);
        }

        // Records the velocity and acceleration a tick left on the vehicle, for the HUD sway.
        void record_motion(Vehicle &v) {
            const auto body = mem::read<std::uintptr_t>(v.entity + k_vehicle_entity_body);
            if (g_get_velocity != nullptr && body != 0) {
                v.velocity.on_tick(*g_get_velocity(body));
            }
            v.acceleration.on_tick(mem::read<Vector4>(v.entity + k_vehicle_entity_acceleration));
        }

        // Records the state the latest sim tick left on the vehicle, noting whether it jumped.
        void record_tick(std::uintptr_t component, Vehicle &v) {
            const LinearTransform root = read_root(v.entity);
            v.snapped = v.snapped || (v.pose.valid() && is_teleport(v.pose.sim(), root));
            v.pose.on_tick(root);
            v.cache_pose.on_tick(read_cache(component));
            record_motion(v);
        }

        // The cache is a plain field the vehicle UI reads every frame to place its markers.
        void write_cache(std::uintptr_t component, const LinearTransform &t) {
            mem::span_at<LinearTransform>(component + k_rvc_transform_cache, 1).front() = t;
        }

        void write_property(std::uintptr_t writer, const LinearTransform &t) {
            const LinearTransform copy = t;
            g_set_property(writer, &copy);
        }

        // Whether `component` and `entity` still point at each other, i.e. the vehicle is alive.
        auto linked(std::uintptr_t component, std::uintptr_t entity) -> bool {
            const auto coll = mem::read<std::uintptr_t>(component + k_component_collection);
            return coll != 0 && mem::read<std::uintptr_t>(coll) == entity &&
                   mem::read<std::uintptr_t>(entity + k_vehicle_entity_component) == component;
        }

        auto active() -> bool {
            auto &reg = registry();
            return reg.enabled<VehicleInterpolationHook>() &&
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
        void write_lights(std::uintptr_t component, Vehicle &v, const LinearTransform &body) {
            std::erase_if(v.lights, [component](std::uintptr_t light) -> bool {
                return mem::read<std::uintptr_t>(light) != g_light_vtable ||
                       mem::read<std::uintptr_t>(light + k_light_vehicle_component) != component;
            });
            for (const std::uintptr_t light : v.lights) {
                write_property(light + k_light_body_property, body);
            }
        }

        auto read_aero(std::uintptr_t aero) -> AeroValues {
            return mem::read<AeroValues>(aero + k_aero_values);
        }

        // Publishes each of the vehicle's active aero values `t` of the way from before its latest
        // tick to after it, dropping components that no longer belong to the vehicle. A component
        // the latest tick did not update shows its values as they are. Unchanged values are not
        // published again.
        void write_aero(std::uintptr_t component, Vehicle &v, float t) {
            std::erase_if(v.aero, [component](const Aero &aero) -> bool {
                return mem::read<std::uintptr_t>(aero.component) != g_aero_vtable ||
                       mem::read<std::uintptr_t>(aero.component + k_aero_vehicle_component) !=
                           component;
            });
            for (Aero &aero : v.aero) {
                const AeroValues latest = read_aero(aero.component);
                if (v.snapped) {
                    // Hold the latest values for the rest of the tick, not only this frame.
                    aero.prev = latest;
                }
                const float blend = aero.tick == g_tick_count ? t : 1.0F;
                for (std::size_t i = 0; i < k_aero_value_count; ++i) {
                    const float value = lerp(aero.prev.at(i), latest.at(i), blend);
                    const auto  writer =
                        aero.component + k_aero_writers + (i * k_aero_writer_stride);
                    if (std::bit_cast<std::uint32_t>(
                            mem::read<float>(writer + k_float_writer_value)) !=
                        std::bit_cast<std::uint32_t>(value)) {
                        g_set_float(writer, &value);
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
            const auto begin = mem::read<std::uintptr_t>(component + k_fx_groups_begin);
            const auto end   = mem::read<std::uintptr_t>(component + k_fx_groups_end);
            if (end < begin || end - begin > k_max_fx_groups * k_fx_group_entry_size) {
                return false;
            }
            for (auto entry = begin; entry < end; entry += k_fx_group_entry_size) {
                if (mem::read<std::uintptr_t>(entry) == group) {
                    return true;
                }
            }
            return false;
        }

        // Queues the effect groups the vehicle's latest ticks placed, unless culled, to be placed
        // from `body`. After a frame with ticks, the groups those ticks placed become the ones to
        // follow.
        void queue_effects(Vehicle &v, bool ticked, const LinearTransform &body) {
            if (ticked) {
                v.fx_groups.swap(v.fx_pending);
                v.fx_pending.clear();
            }
            for (const std::uintptr_t group : v.fx_groups) {
                const auto component = mem::read<std::uintptr_t>(group + k_fx_group_component);
                if (component != 0 && fx_group_live(component, group)) {
                    fx_work().push_back({.group = group, .component = component, .body = body});
                }
            }
        }

        // Has the game place every queued effect group's emitters from the drawn pose: puts that
        // into the group's copy of the vehicle root, runs the group update, and puts the tick's
        // copy back. Effects the tick started are already running, so the update only moves them.
        void replay_effects() {
            for (const FxWork &work : fx_work()) {
                auto &root = mem::span_at<LinearTransform>(work.component + k_fx_root, 1).front();
                const LinearTransform ticked = root;
                root                         = work.body;
                g_fx_replaying               = true;
                g_fx_group_update(work.group, 0);
                g_fx_replaying = false;
                root           = ticked;
            }
            fx_work().clear();
        }

        void restore_all() {
            for_each_vehicle([](std::uintptr_t component, Vehicle &v) -> void {
                if (v.overwritten) {
                    write_root(v.entity, v.pose.sim());
                    write_property(component + k_rvc_body_property, v.pose.sim());
                    write_property(component + k_rvc_transform_property, v.cache_pose.sim());
                    write_cache(component, v.cache_pose.sim());
                    v.overwritten = false;
                }
            });
        }

        // ClientRaceVehicleComponent::onPostPhysicsUpdateSync entry, once per tick per vehicle.
        struct RegisterVehicle {
            [[maybe_unused]] static constexpr std::string_view name = "VehicleInterpolation";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const std::uintptr_t                         component = regs.rcx;
                const std::scoped_lock<std::recursive_mutex> lock(g_mutex);
                if (vehicles().contains(component)) {
                    return;
                }
                const auto coll = mem::read<std::uintptr_t>(component + k_component_collection);
                if (coll == 0) {
                    return;
                }
                const auto entity = mem::read<std::uintptr_t>(coll);
                if (entity != 0 && linked(component, entity)) {
                    vehicles().emplace(component,
                                       Vehicle {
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
                                       });
                }
            }
        };

        // ClientRaceVehicleComponent destructor entry.
        struct ForgetVehicle {
            [[maybe_unused]] static constexpr std::string_view name = "VehicleInterpolation";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const std::scoped_lock<std::recursive_mutex> lock(g_mutex);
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
        struct BeforeTick {
            [[maybe_unused]] static constexpr std::string_view name = "VehicleInterpolation";

            [[maybe_unused]] static void operator()(mem::Registers & /*regs*/) {
                const std::scoped_lock<std::recursive_mutex> lock(g_mutex);
                restore_all();
                // A frame can run several ticks, and each one advances the history so that the
                // frame blends from the second-to-last tick rather than from the last frame's.
                // The roots now hold what the previous tick of this frame left; FrameStart
                // records the last tick.
                if (g_ticks > 0 && active()) {
                    for_each_vehicle([](std::uintptr_t component, Vehicle &v) -> void {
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
        struct FrameStart {
            [[maybe_unused]] static constexpr std::string_view name = "VehicleInterpolation";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const auto factor = mem::read<float>(regs.rbp - k_frame_factor_slot);
                // Outside the lock: the effect replay runs game code.
                if (!draw_vehicles(factor)) {
                    return;
                }
                replay_effects();
            }

            // Writes every vehicle's pose for this frame; false while interpolation is off.
            static auto draw_vehicles(float factor) -> bool {
                const std::scoped_lock<std::recursive_mutex> lock(g_mutex);
                if (!active()) {
                    if (g_was_active) {
                        restore_all();
                        for_each_vehicle([](std::uintptr_t component, Vehicle &v) -> void {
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
                for_each_vehicle([ticked, factor](std::uintptr_t component, Vehicle &v) -> void {
                    if (ticked || !v.pose.valid()) {
                        record_tick(component, v);
                    }
                    v.velocity_now             = v.velocity.frame(factor);
                    v.acceleration_now         = v.acceleration.frame(factor);
                    const LinearTransform body = v.pose.frame(factor);
                    write_root(v.entity, body);
                    v.shown = body;
                    write_property(component + k_rvc_body_property, body);
                    write_lights(component, v, body);
                    if (g_aero_vtable != 0) {
                        write_aero(component, v, v.snapped ? 1.0F : factor);
                    }
                    if (g_fx_group_update != nullptr) {
                        queue_effects(v, ticked, body);
                    }
                    const LinearTransform transform = v.cache_pose.frame(factor);
                    write_property(component + k_rvc_transform_property, transform);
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
        auto find_by_entity(std::uintptr_t entity) -> Vehicle * {
            for (auto &[component, vehicle] : vehicles()) {
                if (vehicle.entity == entity) {
                    return &vehicle;
                }
            }
            return nullptr;
        }

        // HUD sway update, right after it got the vehicle's velocity pointer (rax), vehicle
        // entity in rdi: point it at this frame's blended velocity instead.
        // FX component's update of one effect group, group in rcx and its culled flag in dl, run
        // once per tick per group: notes the groups it places under their vehicle.
        struct FxGroupEntry {
            [[maybe_unused]] static constexpr std::string_view name = "VehicleInterpolation";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (g_fx_replaying || (regs.rdx & 0xFFU) != 0) {
                    return;
                }
                const auto component = mem::read<std::uintptr_t>(regs.rcx + k_fx_group_component);
                if (component == 0) {
                    return;
                }
                const std::scoped_lock<std::recursive_mutex> lock(g_mutex);
                const auto vehicle = mem::read<std::uintptr_t>(component + k_fx_vehicle_component);
                const auto it      = vehicles().find(vehicle);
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
                if (it != vehicles().end() && std::ranges::find(it->second.fx_pending, regs.rcx) ==
                                                  it->second.fx_pending.end()) {
                    it->second.fx_pending.push_back(regs.rcx);
                }
            }
        };

        struct SwayVelocity {
            [[maybe_unused]] static constexpr std::string_view name = "VehicleInterpolation";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const std::scoped_lock<std::recursive_mutex> lock(g_mutex);
                g_player_entity        = regs.rdi;
                const Vehicle *const v = find_by_entity(regs.rdi);
                if (v != nullptr && v->overwritten && v->velocity.valid()) {
                    regs.rax = reinterpret_cast<std::uintptr_t>(&v->velocity_now);
                }
            }
        };

        // HUD sway update, right after it loaded the vehicle's acceleration into xmm3.
        struct SwayAcceleration {
            [[maybe_unused]] static constexpr std::string_view name = "VehicleInterpolation";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const std::scoped_lock<std::recursive_mutex> lock(g_mutex);
                const Vehicle *const                         v = find_by_entity(regs.rdi);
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
        struct AfterRootReset {
            [[maybe_unused]] static constexpr std::string_view name = "VehicleInterpolation";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const std::scoped_lock<std::recursive_mutex> lock(g_mutex);
                reassert_root(regs.rbx);
            }
        };

        // ClientCameraViewManager::postFrameUpdate entry: the cameras read the roots next.
        struct BeforeCameras {
            [[maybe_unused]] static constexpr std::string_view name = "VehicleInterpolation";

            [[maybe_unused]] static void operator()(mem::Registers & /*regs*/) {
                const std::scoped_lock<std::recursive_mutex> lock(g_mutex);
                for_each_vehicle([](std::uintptr_t component, Vehicle &v) -> void {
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

        // Light component's post-physics update, once per sim tick: runs the game's, then notes
        // the light under its vehicle so that every frame FrameStart publishes the drawn pose over
        // the simulated one this just published.
        void light_post_physics(std::uintptr_t light, const void *const update_info) {
            g_light_update(light, update_info);
            const std::scoped_lock<std::recursive_mutex> lock(g_mutex);
            if (!active()) {
                return;
            }
            const auto it =
                vehicles().find(mem::read<std::uintptr_t>(light + k_light_vehicle_component));
            if (it != vehicles().end() &&
                std::ranges::find(it->second.lights, light) == it->second.lights.end()) {
                it->second.lights.push_back(light);
            }
        }

        // Wraps the light component's post-physics update with the function above, after checking
        // the slot still holds the update this was written against (`push rbp; push rbx; push
        // rdi`).
        void patch_light_component(std::uintptr_t vtable_ref) {
            const auto     vtable   = mem::insn::read_rel(vtable_ref + 3);
            const auto     original = mem::read<std::uintptr_t>(vtable + k_light_slot_post_physics);
            constexpr auto k_prologue = std::to_array<std::uint8_t>({0x40, 0x55, 0x53, 0x57});
            if (!std::ranges::equal(mem::span_at<const std::uint8_t>(original, k_prologue.size()),
                                    k_prologue)) {
                logger::get()->warn("NFSRivals VehicleInterpolationHook: light component vtable "
                                    "0x{:X} is not as expected, headlights left at the tick rate",
                                    vtable);
                return;
            }
            g_light_update = reinterpret_cast<LightUpdate>(original);
            g_light_vtable = vtable;
            if (!mem::write(vtable + k_light_slot_post_physics,
                            reinterpret_cast<std::uintptr_t>(&light_post_physics))) {
                g_light_vtable = 0;
                logger::get()->warn("NFSRivals VehicleInterpolationHook: could not patch the light "
                                    "component vtable, headlights left at the tick rate");
            }
        }

        // Active aero component's per-tick update: runs the game's, then notes the component under
        // its vehicle with the values it started from, so that every frame FrameStart publishes
        // values between those and the ones this tick reached.
        auto aero_update(std::uintptr_t aero, const void *const update_info) -> std::uintptr_t {
            const AeroValues                             before = read_aero(aero);
            const auto                                   result = g_aero_update(aero, update_info);
            const std::scoped_lock<std::recursive_mutex> lock(g_mutex);
            if (!active()) {
                return result;
            }
            const auto vehicle = mem::read<std::uintptr_t>(aero + k_aero_vehicle_component);
            const auto it      = vehicles().find(vehicle);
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
                const auto found = std::ranges::find(list, aero, &Aero::component);
                if (found == list.end()) {
                    list.push_back({.component = aero, .prev = before, .tick = g_tick_count});
                } else {
                    found->prev = before;
                    found->tick = g_tick_count;
                }
            }
            return result;
        }

        // Wraps the active aero component's per-tick update with the function above, after
        // checking the slot still holds the update this was written against (`mov rax, rsp;
        // mov [rax+8], rbx`).
        void patch_aero_component(std::uintptr_t vtable_ref) {
            const auto     vtable   = mem::insn::read_rel(vtable_ref + 3);
            const auto     original = mem::read<std::uintptr_t>(vtable + k_aero_slot_update);
            constexpr auto k_prologue =
                std::to_array<std::uint8_t>({0x48, 0x8B, 0xC4, 0x48, 0x89, 0x58, 0x08});
            if (!std::ranges::equal(mem::span_at<const std::uint8_t>(original, k_prologue.size()),
                                    k_prologue)) {
                logger::get()->warn("NFSRivals VehicleInterpolationHook: active aero vtable 0x{:X} "
                                    "is not as expected, aero left at the tick rate",
                                    vtable);
                return;
            }
            g_aero_update = reinterpret_cast<AeroUpdate>(original);
            g_aero_vtable = vtable;
            if (!mem::write(vtable + k_aero_slot_update,
                            reinterpret_cast<std::uintptr_t>(&aero_update))) {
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
        const std::scoped_lock<std::recursive_mutex> lock(g_mutex);
        const Vehicle *const v = active() ? find_by_entity(g_player_entity) : nullptr;
        if (v == nullptr || !v->pose.valid()) {
            return std::nullopt;
        }
        return VehicleStep {.latest = read_root(v->entity), .before = v->pose.sim()};
    }
} // namespace games::nfs::rivals

namespace hooks {
    auto HookTraits<games::nfs::rivals::VehicleInterpolationHook>::install(const Addrs &addrs)
        -> bool {
        namespace nr = games::nfs::rivals;
        nr::g_set_transform =
            reinterpret_cast<nr::SetTransform>(addrs.entity_set_transform.value());
        nr::g_set_property =
            reinterpret_cast<nr::SetProperty>(addrs.transform_property_assign.value());

        // Lifetime hooks first, so no vehicle is tracked without a way to forget it.
        if (!nr::install_one<nr::ForgetVehicle>(nr::g_forget_hook, addrs.rvc_destructor.value()) ||
            !nr::install_one<nr::RegisterVehicle>(nr::g_register_hook,
                                                  addrs.rvc_post_physics_update.value()) ||
            !nr::install_one<nr::BeforeTick>(nr::g_tick_hook, addrs.client_tick.value()) ||
            !nr::install_one<nr::AfterRootReset>(nr::g_reset_hook,
                                                 addrs.rvc_after_root_reset.value()) ||
            !nr::install_one<nr::BeforeCameras>(nr::g_camera_hook,
                                                addrs.camera_views_post_frame_update.value()) ||
            !nr::install_one<nr::FrameStart>(nr::g_frame_hook, addrs.client_frame_factor.value())) {
            nr::g_frame_hook.reset();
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
        if (addrs.fx_group_update &&
            nr::install_one<nr::FxGroupEntry>(nr::g_fx_hook, *addrs.fx_group_update)) {
            nr::g_fx_group_update = reinterpret_cast<nr::FxGroupUpdate>(*addrs.fx_group_update);
        } else {
            logger::get()->warn("NFSRivals VehicleInterpolationHook: particle effect update not "
                                "found, effects left at the tick rate");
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
        logger::get()->info("NFSRivals VehicleInterpolationHook: installed (frame start at 0x{:X})",
                            addrs.client_frame_factor.value());
        return true;
    }
} // namespace hooks
