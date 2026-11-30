# Loom Changelog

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
