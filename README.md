<p align="center">
  <img src="logo.png" width="120" alt="Loom logo">
</p>

<h1 align="center">Loom</h1>

<p align="center">
  A macro bot for Geometry Dash 2.2, built on <a href="https://geode-sdk.org">Geode</a>.<br>
  Record your inputs, replay them frame-perfectly, render them to video.
</p>

> **Status: early / untested.** Loom was written against the Geode v6 SDK and the
> 2.2091 bindings but has **not been compiled or run in-game yet**. Expect to fix
> compile errors and tune the physics hooks (see [Known risks](#known-risks)).
> Issues and PRs are welcome.

## Features

| Area | What Loom does |
| --- | --- |
| **Record / Replay** | Frame-based input recording for player 1 and 2 (jump, left, right for platformers). Works in normal and practice mode: loading a checkpoint rewinds the macro to that frame. |
| **TPS bypass** | Run physics at any ticks-per-second (e.g. 480, 1000). A macro stores its TPS and applies it automatically when loaded. |
| **Speedhack** | Scales game time (and music pitch). |
| **Frame stepper** | Pause the simulation and advance one physics step at a time. |
| **Frame fixes** | Stores player position / rotation / Y velocity at every click and restores it on replay to correct drift. |
| **Practice fix** | Saves extra player state (rotation, velocities) with each checkpoint. |
| **Noclip + Safe mode** | Noclip with a death counter. Safe mode stops progress from being saved when cheats were used. |
| **Hitboxes** | Toggle the game's hitbox display. |
| **Autoclicker** | Hold / release by frame count, per player. |
| **Clickbot** | Plays random click / release sounds from your own sound packs. |
| **Macro editor** | Browse actions, delete single actions, cut after a frame, shift every frame, drop frame fixes. |
| **Save / Load** | Compact binary `.loom` files in the mod's `macros` folder, plus optional autosave on completion. |
| **Renderer** | Replays a macro at a fixed timestep and pipes frames to `ffmpeg` (H.264 mp4). Desktop only. |

### Not implemented (yet)

Trajectory preview, RNG seed control, audio muxing in the renderer, `.gdr` import /
export, and a lock-delta option. PRs welcome.

## Usage

* Open the menu with **Ctrl+L**, the Loom button on the pause screen, or the button on the main menu.
* Defaults (all rebindable in the mod's settings):

| Key | Action |
| --- | --- |
| `Ctrl+L` | Open menu |
| `B` | Start / stop recording |
| `N` | Start / stop replaying |
| `V` | Toggle frame stepper |
| `C` | Advance one frame |
| `Ctrl+N` | Toggle noclip |

**Recording:** open a level, press `B`, play. Die or load a checkpoint and the macro
rewinds to that point. Finish the level or press `B` again to stop, then save it from
the menu (Macro → Save).

**Replaying:** load a macro (Macro → Load), start the same level, press `N`.

**Clickbot:** drop `.ogg`, `.mp3` or `.wav` files into `clicks/click` and `clicks/release`
inside the mod's save directory, then enable Clickbot.

**Rendering:** install [ffmpeg](https://ffmpeg.org), set its path in the mod settings if it
is not on your `PATH`, open the level, load the macro, press Macro → Render, then resume
the game. Output goes to the `renders` folder.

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
src/Renderer.cpp    ffmpeg video renderer
src/ui/             menu, save/load popup, macro editor
```

## Known risks

Because Loom has not been run against the game yet, these are the places most likely to
need adjustment:

* **TPS bypass** replaces `GJBaseGameLayer::getModifiedDelta`. If the game derives its step
  count differently in 2.2091, physics will not match the requested TPS.
* **Input timing**: actions are keyed to `m_gameState.m_currentProgress` and replayed at the
  start of `processCommands`. Check that recorded and replayed clicks land on the same step.
* **Hitboxes** toggles `m_isDebugDrawEnabled` directly.
* **Renderer** relies on `CCRenderTexture::newCCImage`.

## Disclaimer

Loom is a tool for making and watching macros (TAS-style runs). Do not submit macro-played
or cheat-assisted runs to leaderboards or as legitimate completions.

## License

MIT, see [LICENSE](LICENSE).
