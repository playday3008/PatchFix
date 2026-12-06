# NFS.Rivals.PatchFix

Need for Speed Rivals plugin of [PatchFix](../../../README.md). See the main README for diagnostics and building.

Supports the 64-bit `NFS14.exe` v1.4.0.0 (Steam and EA app). The 32-bit `NFS14_x86.exe` is not supported.

## Features

- **Frame rate unlock** - `[FPS] Unlock=true` renders above 30 FPS. The game's simulation keeps running at 30 Hz and the engine draws the frames in between, a mode Frostbite already has and Rivals never turns on. `[FPS] FrameCap` caps it (`0` = uncapped) and `BackgroundFrameCap` caps it while the window is in the background (`0` = same as `FrameCap`). No launch arguments, `commands.txt` or Frosty mods are needed; the plugin overrides the settings each time the game applies them, so the options menu and the user profile cannot undo it.
- **Smooth cars and chase camera** - `[FPS] InterpolateVehicles=true` draws race vehicles between the game's 30 Hz simulation steps. Without it the unlocked game still moves every car in 30 Hz steps, and the chase camera, whose springs run every frame, jitters, drifts away and swings into the car. Each frame, just before the cameras read it, the plugin sets every vehicle's transform, and the transform properties the game publishes to its visuals, to a pose blended between the last two simulated poses, and gives the simulation its real poses back before the next step. Jumps such as resets snap instead of sliding. Car lights (headlight beams included), vehicle markers and the HUD's sway, which follow the car's position, velocity and acceleration, are smoothed the same way.
- **Camera at the game's pace** - `[Hooks] TickCamera=true`. The race cameras step much of their behaviour once per update instead of with elapsed time: their shakes, and the acceleration estimate behind their push-back and field of view. Above 30 FPS the camera shook several times faster when pulling away. The plugin evaluates them once per 30 Hz simulation step, as the game does at 30 FPS, and draws them between their last two shots.
- **Engine sound** - `[Hooks] EngineSound=true`. Car engines are played by a granular synth that restarts a 33 ms frequency slide whenever the target changes and reads it before counting the audio block off. The game sets the target every frame, so above 30 FPS the slide restarted on almost every block, the engine frequency barely moved and the engine played as slow, widely spaced pieces. The plugin starts each slide already advanced by the block being played.
- **Map cursor and zoom at normal speed** - `[Hooks] MapCursor=true`. The world map moves its cursor by the velocity times the frame time squared and applies friction and stick input per frame, and zooms by the frame time squared, so above 30 FPS both slowed down. The plugin scales each step to the time that passed.
- **Damaged parts swing as at 30 FPS** - `[Hooks] LoosePartWobble=true`. Parts hanging off a damaged car get a wobble added every frame, unscaled by the frame time, so above 30 FPS they swung wider and faster. The plugin scales it by the frame time.
- **No title screen hang** - `[Hooks] MoviePlayerLock=true`. When an intro video ends, the game frees its player from the render job while the main thread may already be checking that player for the next frame. Under Wine/Proton the main thread then waits forever; the faster the frame rate, the likelier it is. The plugin makes the check hold the same device lock the game's stop already takes.
- **No AI navigation crash** - `[Hooks] NavMeshUnload=true`. When a streamed world section unloads, the game frees its navmesh data at once but only queues its removal from NavPower, the AI navigation library, and a worker thread removes it later. Until then AI queries can rebuild the navmesh layer from the freed data and crash. The plugin removes the navmesh right away, while its data is still loaded.
- **VSync control** - `[Display] VSync` leaves VSync to the game's option (`game`, default) or forces it `on` or `off`.
- **Pause menu pauses** (experimental, off) - `[Gameplay] PauseInMenu=true` pauses the game's simulation while the free-roam menu is open. The menu is made of game entities that stop updating along with everything else, so it stops responding, and closing it crashes the game; it stays off until that is solved.

## Installation

Place `NFS.Rivals.PatchFix.asi` and `NFS.Rivals.PatchFix.ini` in the `Scripts` folder next to `NFS14.exe`, together with [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases) (x64) named `d3d11.dll` next to `NFS14.exe`. Remove Brawltendo's framerate unlocker first: its `.asi`, its `commands.txt` and its Frosty mod. Releases are tagged `nfs-rivals/vX.Y.Z`.

On Linux / Proton, add `WINEDLLOVERRIDES="d3d11=n,b" %command%` to the launch options.
