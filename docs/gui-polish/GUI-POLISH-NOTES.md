---
title: Flight Tracker GUI polish (overnight session)
date: 2026-12-09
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

## Display styles, night mode and new options (09 Dec)

![[themes_on_panel.jpg]]

- **Four display styles**, chosen under *Settings → Display → Display style*:
  - **Modern**: the default look.
  - **Night**: green monochrome on black, with the backlight dimmed to 25%. Meaning is carried by brightness instead of hue.
  - **Amber**: retro monochrome phosphor.
  - **Daylight**: light surfaces for a bright room.
- **Auto night mode**: switches to Night inside an **adjustable window** and back to your chosen style afterwards. It's checked every 30 s against the synced clock.
  - The *From* and *To* steppers in the Auto night mode row move in 30-minute steps. The default is 22:00–07:00, and the values are stored in NVS (`ui/nstart`, `ui/nend`, in minutes).
  - Windows that cross midnight work. If From equals To, the window is empty and Night never triggers.
  - The steppers are greyed out while auto night is off.
- **Aircraft colours**: *Climb / descend* (as before) or **Altitude**, which uses 5 bands (<5k, 5–15k, 15–25k, 25–35k, >35k ft) plus Ground. The legend follows the mode.
- **Selected aircraft trail** switch is back in Settings.
- Settings is now **two columns**: *Display* and *System*.
- Styles change **live, with no reboot**. The radar screen is rebuilt with the new palette, carrying over Wi-Fi, IP and dialog state. Settings and Wi-Fi restyle in place. Everything is stored in NVS (`ui/theme`, `ui/night`, `ui/colour`).
- All colours live in `src/main/ui/ui_theme.c`. Adding a fifth style means adding one palette entry and a button label.

> [!bug] Fixed while testing on the panel
> - **Crash on live theme change.** `ui_Screen1_screen_destroy()` was nulling 12 widget pointers that belong to the Settings screen (left over from when the location dialog lived on the radar screen). It was only exposed once the radar screen got rebuilt at runtime. Found from a decoded serial backtrace.
> - **Unlocked UI access:** the OpenSky parse, the "waiting" banner, position prediction and boot-time settings loading all touched LVGL or `gAircraft[]` without the lock (LVGL logged *"modifying dirty areas in render"*). All of these now run under the lock.

> [!bug] Unsynced clock read as midnight
> Before SNTP sync the board's clock counts from 1 Jan 1970, and the "not synced" check only rejected years *before* 1970. So the clock showed `00:00` instead of `--:--`, and with a 22:00–07:00 window auto-night would have switched on at every daytime boot until the clock synced. It now treats anything before 2024 as "not synced".

> [!info] Backlight on this board
> This is a **CrowPanel Advance 7" V1.3**. Its STC8 controller (I²C 0x30) takes **0 = brightest … 244 = dimmest, 245 = off**. The V1.2 values (0x05–0x10) do nothing on it. Verified with the webcam: 245 blanks the panel and 200 is visibly dim. `platform_set_backlight()` takes a percentage.

## Tools added
- `flash.sh`: build plus app-flash. Auto-detects the CH340 port and never auto-picks `usbmodem*` (that's the Arduino UNO Q).
- `flash.sh` serial-capture mode: if `.agent/monitor_secs` exists, it logs N seconds of UART output and decodes crash backtraces with `addr2line`.
- `tools/flash-agent.sh`: lets Claude flash and photograph the panel unattended. Run it with `caffeinate -dims ./tools/flash-agent.sh` and stop it with Ctrl-C.
- `tools/headless-preview/`: renders the real LVGL UI to PNG without the board.

## Setup notes
- The **WCH CH34x driver** had been disabled by macOS. It's re-enabled under *System Settings → General → Login Items & Extensions → Driver Extensions*. The board is now `/dev/cu.wchusbserial3110`.

## Not done / ideas
- Touch interactions (tap-select, steppers, settings) weren't exercised on hardware, because I can't touch the panel. Their code paths are unchanged apart from styling.
- The OpenSky parse still writes `gAircraft[]` from the fetch task without the LVGL lock. This is pre-existing and could occasionally cause a one-frame glitch.
- Possible next steps: a configurable night window or a brightness slider, a fifth style (e.g. high-contrast or e-ink-like), and showing range rings in nautical miles as an option.
