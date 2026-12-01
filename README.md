<p align="center">
  <img src="logo.png" width="120" alt="Loom logo">
</p>

<h1 align="center">Loom</h1>

<p align="center">
  A macro bot for Geometry Dash 2.2, built on <a href="https://geode-sdk.org">Geode</a>.<br>
  Record your inputs, replay them frame-perfectly, render them to video.
</p>

> **Status: early.** Loom builds on Windows, macOS and Android through CI. The core (record,
> replay, menu) has been played in-game; newer features such as cloud, render audio and the
> reworked safe mode are new in v0.2.0 and less tested. See [Known risks](#known-risks).

## Features

| Area | What Loom does |
| --- | --- |
| **Record / Replay** | Frame-based input recording for player 1 and 2 (jump, left, right for platformers). Works in normal and practice mode: loading a checkpoint rewinds the macro to that frame. |
| **TPS bypass** | Run physics at any ticks-per-second (e.g. 480, 1000). A macro stores its TPS and applies it automatically when loaded. |
| **Speedhack** | Scales game time (and music pitch). |
| **Frame stepper** | Pause the simulation and advance one physics step at a time. |
| **Frame fixes** | Stores player position / rotation / Y velocity at every click and restores it on replay to correct drift. |
| **RNG seed** | Macros store the random seed of the recorded attempt and restore it on replay (and per checkpoint), so random triggers match. An optional fixed seed makes every attempt start the same. |
| **Practice fix** | Saves extra player state (rotation, velocities) with each checkpoint. |
| **Noclip + Safe mode** | Noclip with a death counter. Safe mode blocks stars, orbs, diamonds, completion and percentages whenever a level was finished with cheats (macro replay, noclip, TPS / speed changes, autoclicker, frame stepper). |
| **Hitboxes** | Toggle the game's hitbox display. |
| **Autoclicker** | Hold / release by frame count, per player. |
| **Clickbot** | Plays random click / release sounds from your own sound packs. |
| **Macro editor** | Browse actions, delete single actions, cut after a frame, shift every frame, drop frame fixes. |
| **Save / Load** | Compact binary `.loom` files in the mod's `macros` folder, plus optional autosave on completion. |
| **Renderer** | Replays a macro at a fixed timestep and pipes frames to `ffmpeg` (H.264 mp4), then adds the level's song. Desktop only. |
| **Cloud** | Upload your macro, browse and download other people's macros by level ID. Whitelisted users can mark their upload as the level's **Spotlight** (best) macro. Macros are stored on Loom's own Cloudflare server ([server/](server/README.md)). |
| **Keybinds** | Every action can be bound in the mod settings (Macro tab → Keybinds). |

### Not implemented (yet)

Trajectory preview, `.gdr` import / export, lock-delta, song triggers and
start positions in render audio. PRs welcome.

## Usage

* Open the menu with **Ctrl+L**, the Loom button on the pause screen, or the button on the main menu.
* Every action has a keybind setting, so you can rebind or clear any of them in Loom's settings
  (Macro tab → Keybinds, or the Geode mod page). Defaults:

| Key | Action |
| --- | --- |
| `Ctrl+L` | Open menu |
| `Ctrl+Shift+L` | Enable / disable Loom (master switch) |
| `B` / `N` | Toggle recording / replaying |
| `Ctrl+S` / `Ctrl+O` | Quick save / quick load (most recent) |
| `Ctrl+R` | Render the loaded macro |
| `V` / `C` | Toggle frame stepper / advance one frame |
| `Ctrl+N` | Toggle noclip |

Unbound by default (set them if you want them): start / stop recording, start / stop replaying,
stop everything, clear macro, cloud, editor, TPS bypass, speedhack, safe mode, hitboxes,
clickbot, autoclicker.

**Recording:** open a level, press `B`, play. Die or load a checkpoint and the macro
rewinds to that point. Finish the level or press `B` again to stop, then save it from
the menu (Macro → Save).

**Replaying:** load a macro (Macro → Load), start the same level, press `N`.

**Clickbot:** drop `.ogg`, `.mp3` or `.wav` files into `clicks/click` and `clicks/release`
inside the mod's save directory, then enable Clickbot.

**Rendering:** install [ffmpeg](https://ffmpeg.org), set its path in the mod settings if it
is not on your `PATH`, open the level, load the macro, press Macro → Render, pick the resolution and FPS and what stays on screen, then resume
the game. With *Clean render* ticked, other mods' GUI is hidden and Globed is switched off until the
render ends. Output goes to the `renders` folder. The level's song is added when the render ends (turn this off with
`Add level audio to renders`); it needs the song file to be downloaded.

**Cloud:** open Macro → Cloud, search a level ID (the current level is filled in) and press Get to download,
or press Upload to share the loaded macro. The level comes from the macro file itself. Your first upload
registers you under your Geometry Dash account name, or as *Anonymous* if you are not logged in.
Whitelisted users are asked whether the upload should be the level's **Spotlight** macro.

## Building

You need the [Geode CLI](https://docs.geode-sdk.org/getting-started/geode-cli) and the Geode SDK (v6).

```bash
geode sdk install
geode sdk update
geode build
```

The resulting `.geode` file is written to `build/`. See the
[Geode docs](https://docs.geode-sdk.org/getting-started/create-mod#build) for platform
specific toolchains.

## Project layout

```
src/Loom.hpp        shared types and the Loom engine class
src/Macro.cpp       macro data and the .loom file format
src/Engine.cpp      record / replay logic, autoclicker, clickbot, persistence
src/Hooks.cpp       game hooks (physics loop, PlayLayer, checkpoints, keybinds)
src/Renderer.cpp    ffmpeg video renderer + audio mux
src/Cloud.cpp       cloud client (server address in src/CloudConfig.hpp)
server/             reference cloud server (Cloudflare Worker)
src/ui/             menu, save/load popup, macro editor
```

## Known risks

Because Loom has not been run against the game yet, these are the places most likely to
need adjustment:

* **TPS bypass** replaces `GJBaseGameLayer::getModifiedDelta`. If the game derives its step
  count differently in 2.2091, physics will not match the requested TPS.
* **Input timing**: actions are keyed to `m_gameState.m_currentProgress` and replayed at the
  start of `processCommands`. Check that recorded and replayed clicks land on the same step.
* **Safe mode** blocks rewards through the stats manager. Mods that read completion some other way
  (cheat indicators, for example) may still report differently.
* **Hitboxes** toggles `m_isDebugDrawEnabled` directly.
* **Renderer** relies on `CCRenderTexture::newCCImage`.

## Community

Join the Discord server: <https://discord.gg/8PqkBtHAW> (the invite link may change over time; the
button inside Loom's menu always points at the current one in the source).

## Disclaimer

Loom is a tool for making and watching macros (TAS-style runs). Do not submit macro-played
or cheat-assisted runs to leaderboards or as legitimate completions.

## License

MIT, see [LICENSE](LICENSE).
