# Flight Tracker

A live aircraft radar for the **Elecrow CrowPanel Advance 7" ESP32-S3** touchscreen.
It pulls real-time ADS-B positions from the [OpenSky Network](https://opensky-network.org/)
and draws them on an ATC-style radar scope with a sweeping arm. Tap any aircraft to see
its callsign, altitude, speed, heading, vertical rate, and distance and bearing from you.

![Flight Tracker main screen](docs/images/radar.png)

**[⬇ Install guide (macOS & Windows)](INSTALL.md)** · **[Latest firmware](https://github.com/LordWhiteley-UK/flight-radar-esp32/releases/latest)** · **[Changelog](CHANGELOG.md)**

---

## Features

**Radar**
- Filled aircraft silhouettes rotated to heading, sized by class (light, narrow-body, wide-body, helicopter).
- Colour by **climb / descend / level / ground**, or by **altitude band**.
- Degree bezel, range rings with distances, smooth sweep (≈21 FPS on the ESP32-S3).
- Callsign labels that avoid each other, the compass letters and the ring numbers.
- Tap to select. The selected aircraft gets an amber ring, a data tag and an optional track trail.
- **Airport markers** with runway direction, worldwide: the radar shows the airports around your location. Tap inside an airport's circle to see its name and distance. Smaller airfields can be added in `src/main/airports.c`.
- **Auto-select:** the nearest airborne aircraft is picked when nothing is selected, so the info panel is never empty.

**Info panel**
- Clock (local time for your location, or UTC), aircraft in range, data age.
- Selected aircraft: callsign, country, altitude, speed, heading, vertical rate, distance and bearing from your location.
- Range (10–500 km) and refresh-interval steppers. Network status and IP.

**Display styles**

![Modern, Night, Amber and Day styles](docs/images/styles.png)

- **Modern**, **Night** (green monochrome with the backlight dimmed), **Amber** (retro phosphor) and **Day** (light).
- Styles switch **instantly**, with no reboot.
- **Auto night mode** with adjustable *From* / *To* times (30-minute steps).

**Setup**
- On-screen Wi-Fi picker and keyboard. No serial console needed.
- One-time web page on the board's IP address for your OpenSky API credentials.
- Settings saved on the board (units, labels, airports, location, range, refresh, style, night window).

---

## Quick start

1. **Install the CH340 USB driver** ([macOS](INSTALL.md#21-macos) / [Windows](INSTALL.md#22-windows)).
2. **Flash the firmware** from your browser at <https://espressif.github.io/esptool-js/> (Chrome or Edge). Use `flight-tracker-v2.1-esp32s3-merged.bin` from the [latest release](https://github.com/LordWhiteley-UK/flight-radar-esp32/releases/latest), at address `0x0`. Or [build it from source](INSTALL.md#3b-route-b--build-from-source).
3. **Join Wi-Fi** on the touchscreen, then open `http://<board-ip>/` and choose the `.json` file you get when you create a free [OpenSky](https://opensky-network.org/) API client.
4. **Set your location** in ⚙ Settings → Location.

Full step-by-step instructions, updating and troubleshooting: **[INSTALL.md](INSTALL.md)**.

---

## Hardware

| | |
|---|---|
| Board | Elecrow **CrowPanel Advance 7.0"** ESP32-S3 HMI (tested on **V1.3**) |
| Display | 800×480 RGB LCD, GT911 capacitive touch |
| MCU | ESP32-S3, 16 MB flash, 8 MB PSRAM |
| USB | USB-C, CH340 USB-serial (`1A86:7522`) |
| Backlight | STC8 controller on I²C `0x30` (V1.3 scale: 0 = max … 244 = min, 245 = off) |

---

## Building

- **Toolchain:** ESP-IDF **v5.3** (developed on v5.3.3), LVGL **8.4** (vendored in `src/components/`).
- **macOS:** `./flash.sh full` the first time, `./flash.sh` after that.
- **Windows:** `idf.py build` and `idf.py -p COMn flash` from the ESP-IDF PowerShell.
- **No board?** `src/simulator/` runs the same UI on your desktop (SDL2), and `tools/headless-preview/` renders the UI to PNG files for quick layout checks.

Details: [INSTALL.md](INSTALL.md) · [DEVELOPER.md](DEVELOPER.md) · [ARCHITECTURE.md](ARCHITECTURE.md)

---

## Repository layout

```
.
├── README.md              ← you are here
├── INSTALL.md             ← install guide for macOS & Windows (start here)
├── CHANGELOG.md           ← what changed in each version
├── DEVELOPER.md           ← code tour, conventions, flashing internals
├── ARCHITECTURE.md        ← how the tasks, timers and data flow fit together
├── flash.sh               ← build + flash helper (macOS / Linux)
├── src/
│   ├── main/              ← firmware: radar, OpenSky client, app state, platform layer
│   │   └── ui/            ← screens, ui_style.h (palette API), ui_theme.c (styles + night mode)
│   ├── components/        ← vendored LVGL 8.4 + GT911 touch driver
│   ├── simulator/         ← SDL2 desktop build of the same UI
│   ├── partitions.csv
│   └── sdkconfig.defaults
├── tools/
│   ├── headless-preview/  ← render the UI to PNG without a board
│   └── flash-agent.sh     ← unattended flash + webcam snapshot loop (development)
└── docs/
    ├── images/            ← screenshots used in these docs
    └── gui-polish/        ← design notes and on-hardware photos for v2.0
```

---

## Credits

- Aircraft data: [The OpenSky Network](https://opensky-network.org/). Please respect their API terms and rate limits.
- Aircraft types and routes: [adsbdb](https://github.com/mrjackwills/adsbdb). Route data there is the work of David Taylor and Jim Mason, and may not be copied into other databases without permission.
- Airports: [OurAirports](https://ourairports.com/data/), public domain.
- UI built with [LVGL](https://lvgl.io/) on [ESP-IDF](https://github.com/espressif/esp-idf).

## License

MIT. See [LICENSE](LICENSE).
