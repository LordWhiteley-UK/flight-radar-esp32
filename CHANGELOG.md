# Changelog

## v2.2 (December 2026)

### New
- **Airports worldwide.** About 4,000 airports with airline service are built in, and the radar shows the ones around your location. Before, only four in southern England were included. `src/main/airports.c` is now just for adding smaller airfields.
- **Local time or UTC.** The clock now follows the time zone of your location, with summer time, so nobody outside the UK has to rebuild the firmware. **Settings → Time zone** switches to UTC or to a zone of your choice. This replaces `FT_TIMEZONE`.

## v2.1 (December 2026)

### New
- **Aircraft type and route** for the selected aircraft, for example "Airbus A320, LIS > LGW, Lisbon to London". They come from [adsbdb](https://www.adsbdb.com/), a free service that needs no key, because OpenSky's live feed has neither. Each aircraft is looked up once, when it is selected. Routes are matched by callsign, so some are missing or out of date. A route that doesn't fit the aircraft's position is shown as "Route unknown".
- **Gatwick and Heathrow** are on the airport list.

### Changed
- **Busy airports:** each airport has a faint boundary, and a tap inside it picks the airport even when parked aircraft cover it. The marker and label are now drawn above parked aircraft.
- Aircraft on the same spot can be stepped through by tapping again.
- The selected-aircraft card is more compact, to make room for the route.
- **Settings → Screen clock** adjusts the display timing (12-22 MHz) for a panel whose picture isn't steady.
- The OpenSky setup page accepts the `.json` file that OpenSky gives you, so there is nothing to copy out of it.
- If aircraft data can't be fetched, the radar says why: key not accepted, daily limit reached, or OpenSky unreachable.
- The Wi-Fi setup screen says when it is connecting, and why it failed.

### Fixed
- The OpenSky secret was written to the serial log when it was saved.
- A failed Wi-Fi connection was retried without any pause, and pressing **Connect** again during that could restart the board. Attempts are now spaced out.
- WPA3 routers that require the newer key exchange are supported, and homes with several access points use the strongest one.
- The display clock and idle level now follow Elecrow's factory firmware (20 MHz instead of 16). The picture jittered on a newer board.
- The display interrupts now run on the core that Wi-Fi doesn't use, to stop late ones shifting the lower part of the picture.
- The network list and IP address were drawn from outside the screen task, which could corrupt the display.

## v2.0 (December 2026)

A full redesign of the interface, plus performance and reliability fixes.
Every change was checked on real hardware.

### New
- **Display styles:** Modern, Night (green monochrome, backlight dimmed to 25%), Amber and Day. They switch live, with no reboot.
- **Auto night mode** with adjustable *From* / *To* times (30-minute steps, default 22:00–07:00).
- **Colour by altitude** (5 bands), as an alternative to climb/descend colours. The legend follows the mode.
- **Distance and bearing** from your location in the selected-aircraft card.
- **Selected-aircraft data tag** on the radar (callsign, altitude, speed).
- **Auto-select** of the nearest airborne aircraft, so the info panel is never blank.
- **Two-column Settings** (Display / System), with the trail toggle restored.
- **Airport markers:** a ring plus a runway-direction bar and a label, drawn under the aircraft. Labels take part in collision avoidance. **Tap an airport** to show its full name and distance for 6 s. A *Show airports* switch is in Settings. The aircraft tap radius is reduced from 60 px to 30 px to match the new silhouettes. The table lives in `src/main/airports.c` and accepts degrees + decimal minutes (`AP_N(50, 46.8)`). Bournemouth (EGHH) and Southampton (EGHI) are included.
- **Time zone** setting (`FT_TIMEZONE`, POSIX TZ string; UK with automatic summer time by default). The clock previously ran on UTC.
- **Prebuilt firmware** in GitHub Releases, plus a browser-flashing route in [INSTALL.md](INSTALL.md).

### Changed
- One consistent colour scheme (`src/main/ui/ui_style.h`, `ui_theme.c`).
- Filled jet silhouettes replace the line crosses. Labels avoid collisions.
- Restructured right panel: header, status, card, controls, footer.
- ATC-style scope: degree bezel, quiet rings, labelled distances. The sweep afterglow now trails the arm instead of leading it.
- Aircraft count and auto-select only consider aircraft **inside the range ring**. OpenSky's query box is square, so its corners return aircraft beyond the ring.
- Vertical rate shown as signed `+984 fpm` in the climb/descend colour.

### Performance
- Radar **9 → 21 FPS**:
  - The sweep redraws only the wedge it moved through.
  - Position prediction redraws once a second instead of four times.
  - The costly filled scope face was dropped.
  - Release builds now use `-O2` (`CONFIG_COMPILER_OPTIMIZATION_PERF`).

### Fixed
- **Blank info card:** the fetch task took the LVGL lock with a 0 ms timeout, so the panel update was usually skipped.
- **Crash on live theme change:** Screen1's destroy routine nulled pointers that belong to the Settings screen.
- **Thread safety:** OpenSky parsing, the waiting banner, position prediction and boot-time settings loading now run under the LVGL lock.
- **Unsynced clock read as midnight:** the pre-SNTP clock (1970) was treated as valid, so the clock showed `00:00` and auto-night saw midnight at boot.
- **Backlight control** rewritten for the CrowPanel **V1.3** controller. The V1.2 commands had no effect.
- **Missing glyphs:** the built-in font has no em dash or middle dot, which showed as boxes.
- **Mid-glyph clipping:** long values like `+1089 fpm` were cut off. Widened column, with ellipsis fallback.
- **Build:** a `format-truncation` error in the Wi-Fi list (exposed by `-O2`) and a `maybe-uninitialized` warning.

### Tooling
- `flash.sh`: build + flash helper with CH340 port auto-detection, plus a serial-capture mode that decodes crash backtraces.
- `tools/headless-preview/`: renders the real LVGL UI to PNG (theme and colour-mode switches, simulated taps), built with the same `-Werror` flags as ESP-IDF.
- `tools/flash-agent.sh`: unattended flash and webcam snapshot loop, used to verify every change on the panel.

## v1.x

The original SquareLine Studio interface by LordWhiteley-UK.
