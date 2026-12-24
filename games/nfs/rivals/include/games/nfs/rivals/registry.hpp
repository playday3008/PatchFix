#pragma once

#include "core/hooks/registry/registry.hpp"

#include "games/nfs/rivals/hooks/borderless.hpp"
#include "games/nfs/rivals/hooks/delayed_events.hpp"
#include "games/nfs/rivals/hooks/engine_sound.hpp"
#include "games/nfs/rivals/hooks/listener_offset.hpp"
#include "games/nfs/rivals/hooks/loose_part_wobble.hpp"
#include "games/nfs/rivals/hooks/map_cursor.hpp"
#include "games/nfs/rivals/hooks/movie_player_lock.hpp"
#include "games/nfs/rivals/hooks/navmesh_unload.hpp"
#include "games/nfs/rivals/hooks/pause.hpp"
#include "games/nfs/rivals/hooks/settings_override.hpp"
#include "games/nfs/rivals/hooks/sim_rate.hpp"
#include "games/nfs/rivals/hooks/tick_camera.hpp"
#include "games/nfs/rivals/hooks/trace.hpp"
#include "games/nfs/rivals/hooks/vehicle_interpolation.hpp"
#include "games/nfs/rivals/hooks/wheel_spin.hpp"
#include "games/nfs/rivals/hooks/wind_animation.hpp"

namespace games::nfs::rivals {
    /// Every Need for Speed Rivals hook, in the order the registry holds them.
    using AllHooks = hooks::hook_list<SettingsOverrideHook,
                                      SimRateHook,
                                      VehicleInterpolationHook,
                                      TickCameraHook,
                                      WheelSpinHook,
                                      LoosePartWobbleHook,
                                      EngineSoundHook,
                                      ListenerOffsetHook,
                                      MapCursorHook,
                                      WindAnimationHook,
                                      MoviePlayerLockHook,
                                      NavMeshUnloadHook,
                                      DelayedEventsHook,
                                      PauseHook,
                                      BorderlessHook,
                                      TraceHook>;

    /// Registry type for the Need for Speed Rivals plugin.
    using RivalsRegistry = hooks::Registry<AllHooks>;

    /// The plugin's single registry instance, created on first use.
    auto registry() -> RivalsRegistry &;
} // namespace games::nfs::rivals
