<!-- markdownlint-disable MD060 -->

# NFS.Rivals.PatchFix

Need for Speed Rivals plugin of [PatchFix](../../../README.md). See the main README for diagnostics and building.

Supports the 64-bit `NFS14.exe` v1.4.0.0 (Steam and EA app). The 32-bit `NFS14_x86.exe` is not supported.

## Features

- **Frame rate unlock** - `[FPS] Unlock=true` renders above 30 FPS. The game's simulation keeps running at 30 Hz and the engine draws the frames in between, a mode Frostbite already has and Rivals never turns on. It also turns on the animation system's pose blending, so animated characters such as the driver are drawn between steps like the cars. `[FPS] FrameCap` caps it (`0` = uncapped) and `BackgroundFrameCap` caps it while the window is in the background (`0` = same as `FrameCap`). No launch arguments, `commands.txt` or Frosty mods are needed; the plugin overrides the settings each time the game applies them, so the options menu and the user profile cannot undo it.
- **Smooth cars and chase camera** - `[FPS] InterpolateVehicles=true` draws race vehicles between the game's 30 Hz simulation steps. Without it the unlocked game still moves every car in 30 Hz steps, and the chase camera, whose springs run every frame, jitters, drifts away and swings into the car. Each frame, just before the cameras read it, the plugin sets every vehicle's transform, and the transform properties the game publishes to its visuals, to a pose blended between the last two simulated poses, and gives the simulation its real poses back before the next step. Jumps such as resets snap instead of sliding. Car lights (headlight beams included), vehicle markers and the HUD's sway, which follow the car's position, velocity and acceleration, are smoothed the same way. The car's particle effects (exhaust, nitrous, sparks, smoke) and its wheels' effects (tire smoke, dust, sparks, splashes) are moved with the drawn car too, and active aero (spoilers and air brakes) is blended between steps like the pose.
- **Camera at the game's pace** - `[Hooks] TickCamera=true`. The race cameras step much of their behaviour once per update instead of with elapsed time: their shakes, and the acceleration estimate behind their push-back and field of view. Above 30 FPS the camera shook several times faster when pulling away. The plugin evaluates them 30 times a second of simulation time, as the game does at 30 FPS, whatever the simulation's rate, and plays the shots back a fixed delay behind the simulation, drawn between three shots, so the camera moves smoothly at any simulation rate. Its reading of the car's speed uses the real simulation time between evaluations, which at rates 30 does not divide alternates between shorter and longer gaps. View switches, looking back and other cuts are shown at once, starting from where the car is drawn so it does not slide into the new view.
- **Engine sound** - `[Hooks] EngineSound=true`. Car engines are played by a granular synth that restarts a 33 ms frequency slide whenever the target changes and reads it before counting the audio block off. The game sets the target every frame, so above 30 FPS the slide restarted on almost every block, the engine frequency barely moved and the engine played as slow, widely spaced pieces. The plugin starts each slide already advanced by the block being played.
- **Hood camera engine sound** - `[Hooks] ListenerOffset=true`. The hood camera moves the listener off the camera by a fixed offset, which the game adds once per simulation step and uses up on the next frame. Above the simulation rate only the frames right after a step had it, so the listener jumped back and forth at the simulation rate: in the hood camera the engine sound pumped and lost about 6 dB, and the pumping made the rev limiter sound sped up in that camera. The plugin keeps the latest step's offset on every frame.
- **Wind at normal speed** - `[Hooks] WindAnimation=true`. Foliage, trees and other wind-swayed meshes advance their sway once per drawn frame, so above 30 FPS the wind blew faster with the frame rate. The plugin scales each step to the time the frame took.
- **Smooth wheels** - `[Hooks] WheelSpin=true`. The game blends a wheel's steering and suspension between simulation steps but takes its spin from the latest step, so above 30 FPS the wheels turned in 30 Hz steps. The plugin blends the spin angle of the last two steps too, forward through as many turns as the wheel made, so fast wheels never appear to spin backwards from the blend.
- **Map cursor and zoom at normal speed** - `[Hooks] MapCursor=true`. The world map moves its cursor by the velocity times the frame time squared and applies friction and stick input per frame, and zooms by the frame time squared, so above 30 FPS both slowed down. The plugin scales each step to the time that passed.
- **Damaged parts swing as at 30 FPS** - `[Hooks] LoosePartWobble=true`. Parts hanging off a damaged car get a wobble added every frame, unscaled by the frame time, so above 30 FPS they swung wider and faster. The plugin scales it by the frame time.
- **Title screen hang** - `[Hooks] MoviePlayerLock=true`. The title screen can hang for good when an intro video ends, more often the faster the frame rate, seen under Wine/Proton. As traced, the game frees the video's player from the render job while the main thread may already be checking that player for the next frame. The plugin makes that check hold the same device lock the game's stop already takes. The trace is not conclusive, so treat this as a likely fix.
- **No AI navigation crash** - `[Hooks] NavMeshUnload=true`. When a streamed world section unloads, the game frees its navmesh data at once but only queues its removal from NavPower, the AI navigation library, and a worker thread removes it later. Until then AI queries can rebuild the navmesh layer from the freed data and crash. The plugin removes the navmesh right away, while its data is still loaded.
- **Other simulation rates** - `[Hooks] SimRate=true`. The game simulates at 30 Hz; a `-GameTime.ForceSimRate` launch option can run it faster, for example at 60 Hz for less input delay. About thirty places in the game, among them pursuit tech, busts, triggers, explosions, health and the did-not-finish countdown, step their timers by a fixed 1/30 s per tick and ran twice as fast at 60 Hz; the plugin has them use the real tick length, read once from the game's first timing settings. It plans at startup and patches once, on the game's main thread, when the game applies those settings, or on the first frame after its plan is ready if that came later. That late case is patched from the hook's own per-frame callback; if the callback cannot be installed the plugin logs a warning, and settings applied before the plan is ready are then no longer patched late. It needs `SettingsOverride`. The plugin's own fixes follow the simulation's rate too: the race cameras still run 30 times a second and the wheels spin by the real tick. `[FPS] SimCatchUp=true` raises the engine's `ClampTicks`, which the game ships at 1, to ceil(rate / 15) so a slow frame runs the ticks it owes, and lifts the single-player one-tick time-step cap (`EnableSinglePlayerFixedTick`), both only once `SimRate`'s plan is ready: without it the game slows down whenever the frame rate drops below the simulation rate, to 2/3 speed at 40 FPS and 60 Hz. With it the game keeps its speed down to 15 FPS. At 30 Hz nothing changes.
- **No crash from quick menu toggling** - `[Hooks] DelayedEvents=true`. Opening and closing the free-roam menu quickly, as when tapping Esc during a pursuit, could crash the game. A delay entity forwards each event it gets after a delay by queueing it, with a pointer to itself, on a shared timer; torn down, it only takes its queued events back when its delay still reads above zero, so a menu that closed at the wrong moment left events queued that later fired into the freed entity. The plugin takes back every queued event of a delay entity when it is torn down.
- **VSync control** - `[Display] VSync` leaves VSync to the game's option (`game`, default) or forces it `on` or `off`.
- **Borderless fullscreen** - `[Display] Borderless=true` shows the game in a borderless window covering its monitor instead of exclusive fullscreen, so alt-tabbing is instant and there is no mode switch. The game renders at the monitor's resolution. The options menu's Fullscreen choice is tracked while it is on, still saves to your profile and applies once it is off; turning it off returns the window at the resolution chosen in the options (`FullscreenWidth` and `FullscreenHeight`). Fitting the window waits while it is minimized, and the window can still be moved between monitors (see Known issues for a resolution change on a secondary monitor). On Windows, start the game with it on so the process is DPI aware and a scaled desktop gets the native resolution.
- **Pause menu pauses** (experimental, off) - `[Gameplay] PauseInMenu=true` freezes the world while the free-roam menu is open, in a game you host with no other player. Pausing the whole simulation would stop the menu too, since it is made of game entities that update in the same passes, so the game keeps running the menu and two things are frozen instead: the local server (spawning, heat, pursuit timers) and the client's physics world, which moves every car. Controller rumble stops, the race camera holds where the frozen cars stand and goes on from there without a jump, and game audio pauses while the menu, HUD and music keep playing. The held race camera and the held loose parts come from `TickCamera` and `LoosePartWobble`, which need `SettingsOverride`. A fault in any of the pause's callbacks stops pause-in-menu for the rest of the session. Race times and pursuit tech, which run on the game's network clocks, distant cars and AI drivers with their map markers, tire sounds and marks, and the time of day are held too, particles and effects stand still and engine sounds go silent.

## Installation

Place `NFS.Rivals.PatchFix.asi` and `NFS.Rivals.PatchFix.ini` in a `plugins` or `scripts` folder next to `NFS14.exe`, together with [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases) (x64) named `dsound.dll` next to `NFS14.exe`. Remove Brawltendo's framerate unlocker first: its `.asi`, its `commands.txt` and its Frosty mod. The plugin waits for the game's Origin DRM to decrypt its code before patching, up to 10 minutes. Releases are tagged `nfs-rivals/vX.Y.Z`.

On Linux / Proton, add `WINEDLLOVERRIDES="dsound=n,b" %command%` to the launch options.

## Configuration

All settings are in `NFS.Rivals.PatchFix.ini`. The `[FPS]`, `[Display]`, `[Gameplay]` and `[Debug] Trace` keys apply while the game is running.

### \[FPS\]

| Key                   | Default | Values | Description |
|-----------------------|---------|--------|-------------|
| `Unlock`              | `true`  | `true`, `false` | Render above 30 FPS. `false` = stock 30 FPS. |
| `FrameCap`            | `0`     | `0` (below `1`) = uncapped, or an FPS value | Frame cap while unlocked. VSync, when on, also limits the frame rate to the refresh rate. |
| `BackgroundFrameCap`  | `30`    | `0` (below `1`) = same as `FrameCap`, or an FPS value | Frame cap while the window is in the background. |
| `InterpolateVehicles` | `true`  | `true`, `false` | Draw race vehicles, their lights, effects, aero and markers between simulation steps. Only while unlocked. |
| `SimCatchUp`          | `true`  | `true`, `false` | At a simulation rate other than 30 Hz, raise the engine's `ClampTicks` (shipped at 1) so a slow frame runs the ticks it owes, and lift the single-player one-tick time-step cap, so the game keeps its speed down to 15 FPS. Needs `SettingsOverride` and `SimRate`. |

### \[Display\]

| Key          | Default | Values | Description |
|--------------|---------|--------|-------------|
| `VSync`      | `game`  | `game`, `on`, `off` | Leave VSync to the game's option, or force it on or off. |
| `Borderless` | `false` | `true`, `false` | Borderless window covering the monitor instead of exclusive fullscreen. |

### \[Gameplay\]

| Key           | Default | Values | Description |
|---------------|---------|--------|-------------|
| `PauseInMenu` | `false` | `true`, `false` | Freeze the world while the free-roam menu is open, in a game you host with no other player. Experimental. |

### \[Debug\]

| Key            | Default | Values | Description |
|----------------|---------|--------|-------------|
| `Trace`        | `false` | `true`, `false` | Log UI messages and session state for bug reports; F10 writes the player car's recent motion and camera updates. Needs `[Hooks] Trace=true` at startup. |

### \[Hooks\]

Toggle individual hooks. A hook off at startup stays off until the next launch. The Default column is the value in the shipped INI; a missing key means on. A hook marked hot-reloadable stops at once when turned off while the game runs; `SimRate`'s patch stays until restart. Accepts `true`/`false`, `yes`/`no`, `on`/`off`, `1`/`0`.

| Key                    | Default | Description |
|------------------------|---------|-------------|
| `SettingsOverride`     | `true`  | Frame rate unlock, frame caps and VSync. Turning it off while running gives every setting back to the game. |
| `VehicleInterpolation` | `true`  | Smooth cars and chase camera. Needs `SettingsOverride`. Hot-reloadable. |
| `TickCamera`           | `true`  | Camera at the game's pace. Needs `SettingsOverride`. Hot-reloadable. |
| `WheelSpin`            | `true`  | Smooth wheels. Needs `SettingsOverride`. Hot-reloadable. |
| `LoosePartWobble`      | `true`  | Damaged parts swing as at 30 FPS. Needs `SettingsOverride`. Hot-reloadable. |
| `EngineSound`          | `true`  | Engine sound. Hot-reloadable. |
| `ListenerOffset`       | `true`  | Hood camera engine sound. Hot-reloadable. |
| `MapCursor`            | `true`  | Map cursor and zoom at normal speed. Needs `SettingsOverride`. Hot-reloadable. |
| `WindAnimation`        | `true`  | Wind at normal speed. Needs `SettingsOverride`. Hot-reloadable. |
| `MoviePlayerLock`      | `true`  | Title screen hang. Hot-reloadable. |
| `NavMeshUnload`        | `true`  | No AI navigation crash. Hot-reloadable. |
| `DelayedEvents`        | `true`  | No crash from quick menu toggling. Hot-reloadable. |
| `SimRate`              | `true`  | Other simulation rates. Needs `SettingsOverride`. Read at startup; its patch stays until restart. |
| `Pause`                | `true`  | Pause menu pauses. Hot-reloadable. |
| `Borderless`           | `true`  | Borderless fullscreen. Hot-reloadable. |
| `Trace`                | `false` | Logging for bug reports |

## Known issues

- At simulation rates above 30 Hz the race camera trails the car by one extra camera step (16.7 ms at 60 Hz), the price of playing the shots back at a fixed delay.
- Under real acceleration at simulation rates 30 does not divide, such as 45 Hz, the race camera's reading of the car's acceleration ripples slightly between evaluations, between about 0.75x and 1.5x of the real value and averaging close to it.
- With `PauseInMenu`, objects that follow a timeline, such as the cable car, keep moving while paused, and an active pursuit tech's lightning effect ends early: when the game resumes it only shows its last stage.
- With `Borderless` on a secondary monitor, a resolution change in the options menu that keeps the window's size, such as picking the monitor's own resolution, moves the window to the monitor at the top left of the desktop, as the game moves it there; drag or move it back with Win+Shift+Arrow.
- With `Borderless`, the profile load writes Fullscreen directly, and the plugin only sees it when the frame is presented. A profile load that turns Fullscreen off while `Borderless` holds it off may be missed, so the game can come back in exclusive fullscreen once `Borderless` is turned off.
- With `Borderless`, the restored window's client area is sized with the system DPI, so on a per-monitor scaled secondary monitor it can be a few pixels off the chosen resolution.
- Simulation rates other than 30 Hz are experimental. The timers the plugin adjusts were found by searching the game's code; timing kept in game data or counted in ticks elsewhere can still run fast, the car's physics take finer steps and may handle slightly differently, and online play with players at another rate is untested.
- At very low frame rates, with the CPU fully loaded, the driver can fall out of step with the car.

## Structs

The hooks read the game's objects through `include/games/nfs/rivals/structs.hpp`, generated from the game's Frostbite reflection by [frostbite-structs](../../../devtools/frostbite/README.md); fields and types the reflection lacks go in `frostbite/overlay.toml`. Do not edit the header. From the repo root, with a dump of `NFS14.exe` v1.4.0.0, regenerate it and check that the committed header is current:

```sh
uv run frostbite-structs games/nfs/rivals/frostbite/config.toml --dump <NFS14 dump>
uv run frostbite-structs games/nfs/rivals/frostbite/config.toml --dump <NFS14 dump> --check
```

A signature in `game_data.hpp` that embeds an overlay field's offset gets a `patterns::encodes` assert in `src/layout_checks.cpp`, so moving the field fails the build instead of leaving the signature stale.
