---
title: Flight Tracker GUI polish (overnight session)
date: 2026-12-08
project: "[[flight-tracker-esp32]]"
branch: gui-polish
tags: [esp32, lvgl, flight-tracker, gui]
---

# Flight Tracker: GUI polish

> [!info] Where everything is
> Branch **`gui-polish`** in `~/workspace/flight-radar-esp32`. Each step is its own commit, so `git log` shows the history and any step can be reverted.
> Every change was previewed in the headless simulator, flashed by `tools/flash-agent.sh`, and checked on the real panel through the EMEET webcam.

![[before_after.jpg]]

## What changed

### Look and layout
- **One palette** (`src/main/ui/ui_style.h`) used by every screen and by the radar renderer. Amber only ever means *selected*. Aircraft colours now match the legend (level flight used to be drawn green while the key said white).
- **Right panel restructured:** header (title, clock, settings), status line (aircraft in range, data age), *Selected* card with a 2×3 grid (altitude, speed, heading, vertical rate, **distance**, **bearing** from your location), range/refresh steppers, network footer. Nothing scrolls any more.
- **Radar:** degree bezel, quiet range rings, labelled ring distances, faint crosshair, sweep afterglow now *trails* the arm (it used to lead it).
- **Settings and Wi-Fi screens** restyled to match. Reset actions are outlined in red, the location editor is full-screen, and the broken `·` glyph in the title is fixed.

![[settings_panel.jpg]]

### Aircraft and labels
- **Filled jet silhouettes** (three convex polygons, rotated to heading) replace the thin crosses that read as crosshairs.
- **Label collision avoidance:** callsigns try 8 positions around the aircraft, avoid each other, other aircraft, N/E/S/W and ring numbers, and are dropped when there's no room.
- **Selected data tag** on the scope: callsign plus altitude and speed.
- Vertical rate is aviation-style **`+984 fpm`**, coloured for climb or descent.

### Behaviour fixes
- **Auto-select:** the nearest airborne aircraft is selected whenever nothing is, so the card is never blank. A selection that flies off the scope moves on.
- > [!bug] Root cause of the blank info card
  > After each fetch the code took the LVGL lock with a **0 ms timeout**. The radar redraws every 30 ms, so the lock was usually busy and the selection/panel update was silently skipped. The fetch now waits up to 1 s, and the selection is also re-checked from the LVGL timer.
- Count, auto-select and selection only consider aircraft **inside the range ring**. OpenSky's query box is square, so its corners return aircraft beyond the ring that are never drawn.
- Placeholders use `--`. The built-in Montserrat font has no em dash and showed a box.

### Performance: 9 → 21 FPS
Measured with LVGL's on-screen perf monitor, read through the webcam.

| Step | FPS |
|---|---|
| Start (whole 460×460 scope redrawn every 30 ms) | 7–9 |
| Sweep redraws only the wedge it moved through | 13 |
| Position redraw 4×/s → 1×/s, drop masked scope fill | 13 |
| Build with `-O2` (`CONFIG_COMPILER_OPTIMIZATION_PERF`) instead of `-Og` | **21** |

> [!warning] Build-flag side effects
> `-O2` exposed a pre-existing `format-truncation` error in the Wi-Fi list (fixed by capping SSIDs at 32 characters). The headless preview now builds with the same `-Werror` flags as ESP-IDF, so this kind of error shows up before flashing.

## Tools added
- `flash.sh`: build plus app-flash. Auto-detects the CH340 port and never auto-picks `usbmodem*` (that's the Arduino UNO Q).
- `tools/flash-agent.sh`: lets Claude flash and photograph the panel unattended. Run it with `caffeinate -dims ./tools/flash-agent.sh` and stop it with Ctrl-C.
- `tools/headless-preview/`: renders the real LVGL UI to PNG without the board.

## Setup notes
- The **WCH CH34x driver** had been disabled by macOS. It's re-enabled under *System Settings → General → Login Items & Extensions → Driver Extensions*. The board is now `/dev/cu.wchusbserial3110`.

## Not done / ideas
- Touch interactions (tap-select, steppers, settings) weren't exercised on hardware, because I can't touch the panel. Their code paths are unchanged apart from styling.
- The OpenSky parse still writes `gAircraft[]` from the fetch task without the LVGL lock. This is pre-existing and could occasionally cause a one-frame glitch.
- Possible next steps: a heading/track trail option in Settings, an altitude-coloured band, and a dimming schedule for night use.
