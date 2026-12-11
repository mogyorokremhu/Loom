# Loom Changelog

## v0.6.2
* Frame fixes now record the player's state every few frames (default every 8, adjustable in the
  Hacks tab) instead of only on clicks, and replays correct the position on each of them. This keeps
  replays on the recorded path, so the icon no longer drifts into walls between clicks
* Replay corrections that are larger than a tiny amount are logged (`[Loom] replay drift at frame N`)
  so the size of the drift can be checked
* Macros recorded with older versions still work; they just have fewer corrections

## v0.6.1
* Fix noclip dying every so often: the game's anti-cheat spike is now blocked and its damage
  check is skipped while noclip is on
* Deaths during a replay are logged with the frame and the object id (`[Loom] player died during
  the replay ...`) to help find desyncs

## v0.6.0
* New menu design in classic Geometry Dash style: a tab column on the left, a dark settings panel
  with gold section titles, aligned toggle and input rows, and a status bar that shows the state
  (red while recording, green while replaying) and the size of the loaded macro
* Quick links (Keybinds, Folders, Discord) moved into the tab column
* Lists (Load, Save, editor, cloud) use GD's alternating brown rows inside a dark frame
* The Render popup groups its options into panels

## v0.5.0
* RNG seed control: macros now store the random number generator seed of the attempt they were
  recorded in, and replays restore it, so random triggers play out the same way
* Checkpoints save and restore the RNG state, so retries in practice mode stay consistent
* Optional fixed seed (Speed tab) to start every attempt with the same seed
* The seed is logged at the start of each attempt (`[Loom] RNG seed ...`) to help check that a
  replay matches the recording

## v0.4.0
* The Render button now opens an options popup: resolution (presets or custom, aspect ratio is
  kept), FPS, and tick boxes for the progress bar and the percentage
* Clean render option: hides every other mod's on-screen GUI and the in-game buttons, and switches
  Globed off for the duration of the render (it is switched back on afterwards)
* Discord button in the menu (the invite link lives in `src/Links.hpp`)
* The `Render FPS` setting is gone; the FPS is chosen in the render popup

## v0.3.4
* Rendering now reads each finished frame straight from the screen instead of re-drawing the
  scene into a separate buffer, which produced black video
* Stops with a clear message if no frame is captured within 3 seconds

## v0.3.3
* Fix rendered videos being completely black: the capture target now has a depth / stencil
  buffer like the game's own screen
* Warn (and log) when the first second of a render contains no picture

## v0.3.2
* Added a Folders button to the Macro tab that opens Loom's save folder (macros, renders,
  autosave, clicks)
* The full path of a finished render is written to the Geode log

## v0.3.1
* Rendering now checks that ffmpeg can be started and tells you if it cannot, instead of silently
  producing nothing
* ffmpeg's error output is written to `renders/ffmpeg.log`
* Fix the audio step of rendering failing on Windows: ffmpeg is now launched as a proper hidden
  process instead of through a pipe that does not work in the game

## v0.3.0
* The cloud now only talks to Loom's own Cloudflare server; the server URL setting is gone
* Uploads read the level ID, name and length from the macro file, so no level has to be picked
* Macros store the author: your Geometry Dash account name when logged in, otherwise "Anonymous"
* Whitelisted users choose between **Spotlight** (the level's best macro) and a standard upload;
  everyone else uploads standard macros. Spotlight is the new name for "featured"
* Anonymous uploads are supported

## v0.2.1
* TPS bypass: keep its own leftover-time counter, guard against an invalid time warp, and turn
  itself off with a notification if the game stops advancing instead of freezing the player
* Log the first few TPS bypass values to the Geode log to help diagnose problems

## v0.2.0
* Renderer adds the level's song to the video (can be turned off)
* Safe mode now blocks stars, orbs, diamonds, completion and percentages, and counts every cheat
  used during the attempt
* Every action has a rebindable keybind; added quick save / load, render, start / stop variants
  and a master enable / disable switch
* Cloud: upload and download macros by level, with automatic featured macros for whitelisted users
  (reference server in `server/`)

## v0.1.1
* Fix macro names and rows not showing in the Load / Save list and the macro editor
* Move the in-game status label below the progress bar

## v0.1.0
* Initial release: recording, replaying, TPS bypass, speedhack, frame stepper,
  practice fix, frame fixes, noclip, safe mode, hitboxes, autoclicker, clickbot,
  macro editor, save/load, video renderer.
