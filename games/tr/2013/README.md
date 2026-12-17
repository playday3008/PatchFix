<!-- markdownlint-disable MD060 -->

# TR.2013.PatchFix

Tomb Raider (2013) plugin of [PatchFix](../../../README.md). See the main README for diagnostics and building.

## Features

- **HUD relayout** - fixes HUD elements drawn partly off-screen or stuck in the top-left corner on the current PC build (Patch 838, Steam build 9573671): interaction prompts, collectible counters, notifications, the salvage counter. Since Patch 829 each HUD movie applies its screen layout only on its first two frames, so anything created before the layout settles keeps a wrong placement. The fix applies it every frame again, as build `743.0` does.
- **Camera shake toggle** - `[Camera] DisableShake=true` removes camera shake in gameplay: the wobble and the brief FOV pulse on impacts. Cutscenes keep the shake animated into them. Off by default. The hex edit on PCGamingWiki only covers the first of these four sites, and only on build `743.0`.
- **Ultrawide cutscenes** - in-engine cutscenes stay Hor+ in exclusive fullscreen on displays wider than 16:9. The game computes their field of view from the monitor's aspect in exclusive fullscreen but from 16:9 in a window, so they were cropped at the top and bottom unless you played windowed. `[Camera] ClampCinematicAspect=false` restores stock behavior.
- **Field of view** - `[Camera] FovMultiplier` scales the field of view of the gameplay cameras: exploring, climbing, aiming and scripted gameplay cameras. Cutscenes keep their framing. It scales the value each camera computes every frame instead of editing camera data, which is where the community FOV tool on PCGamingWiki stops Lara climbing some walls and crawling through gaps. `1.0` (stock) by default.
- **Frame limiter** - `[FPS] FrameCap` caps the frame rate; `0` (off) by default. The game has no cap of its own besides VSync, and at high frame rates the QTE in the Endurance boss fight never shows its second prompt. `FrameCap=60` replaces the external 60 FPS cap PCGamingWiki suggests.
- **Voice language is saved** (Epic only) - the voice language chosen in the options menu is written to the `VOLanguage` setting the game reads at startup and when Display Options are applied, so it no longer reverts, and the options menu shows the voice language actually in use instead of a different one. The menu also stops offering Chinese, Czech, Dutch, Korean and Portuguese, which ship without voice-over and play English. This replaces the registry edit on PCGamingWiki. The hook does not apply on Steam or GOG and is skipped there, with its patterns logged as not found; on Steam the voice language follows the Steam client language.
- **Saves work across Steam and Epic, and load on GOG** - save files copied between the Steam and Epic versions load, and both load on GOG. The game state is the same in both; the Steam build additionally stores each save's slot info (date, progress) after the game state and reads the load-menu entry from there, while Epic reads it from the start of the game state. Epic rejected Steam saves as corrupt because of those 40 extra bytes; such a save is now decompressed again with room for them and accepted only if that passes zlib's checksum. The Steam build loaded Epic saves but listed them without a date or progress (`0000/00/00 - 00:00`); the slot info is now filled from the start of the game state. The two usually match but not always, so a moved save can show a slightly different date or progress than on its original version. GOG stores saves the way Steam does: Steam saves load there unchanged, and Epic saves get their slot info filled the same way.
- **Multiplayer camera** - the camera turns with the mouse in multiplayer, where it often stayed still with the cursor shown until a display setting was changed (PCGamingWiki lists changing the resolution or toggling exclusive fullscreen as the workaround). The highlight drawn over menu items switches the mouse to cursor mode and locks it there; only its fade-out releases the lock, and the multiplayer menus can remove it without fading out, so every later switch back to mouselook was ignored. The lock is now released when the highlight goes away.
- **Multiplayer achievements follow the profile** - the profile records every achievement earned, and on reaching the main menu the game unlocks in Steam or Epic each single-player one it lists, so a profile copied to the other version brings those along. It never does this for multiplayer achievements, which stayed locked until earned again. They are now unlocked the same way, without a popup.

## Supported builds

- **Steam** and **Epic**: the current PC build (Patch 838). Every feature above, except where a feature names one store.
- **GOG**: GOG's build is an older one (May 2013, before Patch 829). Camera shake toggle, field of view and frame limiter work. The HUD relayout is not needed there: the HUD is placed correctly without it. Steam and Epic saves load there. The multiplayer camera fix does not apply, as the GOG version has no multiplayer. Ultrawide cutscenes are included but not yet checked on an ultrawide display. The saved voice language and multiplayer achievements are not supported on GOG.

## Installation

The game is 32-bit, so it needs the x86 build of an ASI loader. Place `TR.2013.PatchFix.asi` and `TR.2013.PatchFix.ini` next to `TombRaider.exe` together with [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases) (Win32) named `version.dll`. Releases are tagged `tr-2013/vX.Y.Z`.

On Linux / Proton, add `WINEDLLOVERRIDES="version=n,b" %command%` to the launch options.

## Configuration

All settings are in `TR.2013.PatchFix.ini`. The `[UI]`, `[Camera]` and `[FPS]` keys apply while the game is running.

### \[UI\]

| Key                  | Default | Values          | Description |
|----------------------|---------|-----------------|-------------|
| `RelayoutEveryFrame` | `true`  | `true`, `false` | Re-run each HUD movie's screen layout every frame, as before Patch 829. |

### \[Camera\]

| Key                    | Default | Values          | Description |
|------------------------|---------|-----------------|-------------|
| `DisableShake`         | `false` | `true`, `false` | Remove camera shake in gameplay. |
| `ClampCinematicAspect` | `true`  | `true`, `false` | Keep in-engine cutscenes Hor+ in exclusive fullscreen on displays wider than 16:9. |
| `FovMultiplier`        | `1.0`   | any positive float | Scale the gameplay camera's field of view. `1.0` = stock, `1.2` = 20% wider. |

### \[FPS\]

| Key        | Default | Values | Description |
|------------|---------|--------|-------------|
| `FrameCap` | `0`     | `0` (below `1`) = off, or an FPS value | Frame rate cap. Caps from `1` to `15` are raised to `15`, below which the game runs in slow motion. |

### \[Hooks\]

Toggle individual hooks. Accepts `true`/`false`, `yes`/`no`, `on`/`off`, `1`/`0`.

| Key                 | Default | Description |
|---------------------|---------|-------------|
| `MovieRelayout`     | `true`  | HUD relayout |
| `CameraShake`       | `true`  | Camera shake toggle |
| `CinematicAspect`   | `true`  | Ultrawide cutscenes |
| `VoiceLanguage`     | `true`  | Save the voice language (Epic). Hot-reloadable. |
| `FovScale`          | `true`  | Field of view |
| `FrameLimiter`      | `true`  | Frame limiter |
| `SaveCompatibility` | `true`  | Saves across Steam and Epic, and from both on GOG. Hot-reloadable. |
| `MultiplayerMouse`  | `true`  | Multiplayer camera. Hot-reloadable. |
| `AchievementSync`   | `true`  | Multiplayer achievements follow the profile. Hot-reloadable. |
