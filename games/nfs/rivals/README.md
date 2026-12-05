# NFS.Rivals.PatchFix

Need for Speed Rivals plugin of [PatchFix](../../../README.md). See the main README for diagnostics and building.

Supports the 64-bit `NFS14.exe` v1.4.0.0 (Steam and EA app). The 32-bit `NFS14_x86.exe` is not supported.

## Features

- **Frame rate unlock** - `[FPS] Unlock=true` renders above 30 FPS. The game's simulation keeps running at 30 Hz and the engine draws the frames in between, a mode Frostbite already has and Rivals never turns on. `[FPS] FrameCap` caps it (`0` = uncapped) and `BackgroundFrameCap` caps it while the window is in the background (`0` = same as `FrameCap`). No launch arguments, `commands.txt` or Frosty mods are needed; the plugin overrides the settings each time the game applies them, so the options menu and the user profile cannot undo it.
- **Smooth cars and chase camera** - `[FPS] InterpolateVehicles=true` draws race vehicles between the game's 30 Hz simulation steps. Without it the unlocked game still moves every car in 30 Hz steps, and the chase camera, whose springs run every frame, jitters, drifts away and swings into the car. Each frame, just before the cameras read it, the plugin sets every vehicle's transform, and the transform properties the game publishes to its visuals, to a pose blended between the last two simulated poses, and gives the simulation its real poses back before the next step. Jumps such as resets snap instead of sliding. Vehicle markers and the HUD's sway, which follow the car's position, velocity and acceleration, are smoothed the same way.
- **VSync control** - `[Display] VSync` leaves VSync to the game's option (`game`, default) or forces it `on` or `off`.
- **Pause menu pauses** - `[Gameplay] PauseInMenu=true` stops the game while the pause menu is open: the race, traffic, cops and timers freeze and resume where they were. The game runs single-player as its own local session and never pauses it; the engine has a working pause that nothing in the game turns on, and the plugin switches it on while the menu holds game audio paused. It only does so when the game hosts its own session, never as a client of another host.

## Installation

Place `NFS.Rivals.PatchFix.asi` and `NFS.Rivals.PatchFix.ini` in the `Scripts` folder next to `NFS14.exe`, together with [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases) (x64) named `d3d11.dll` next to `NFS14.exe`. Remove Brawltendo's framerate unlocker first: its `.asi`, its `commands.txt` and its Frosty mod. Releases are tagged `nfs-rivals/vX.Y.Z`.

On Linux / Proton, add `WINEDLLOVERRIDES="d3d11=n,b" %command%` to the launch options.
