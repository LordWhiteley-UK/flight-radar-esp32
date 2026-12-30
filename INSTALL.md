# Installing Flight Tracker

This guide takes you from a new board to a working radar on **macOS** or **Windows**.

There are two ways to install. Pick one:

| | Route A: flash from the browser | Route B: build from source |
|---|---|---|
| For | Most people | Anyone changing the code |
| You install | A USB driver | A USB driver + the ESP-IDF toolchain (~2 GB) |
| Time | ~10 minutes | ~45 minutes the first time |
| Needs | Chrome or Edge | Terminal / PowerShell |

Both routes then use the same [first-boot setup](#4-first-boot-setup).

---

## Contents

1. [What you need](#1-what-you-need)
2. [Install the USB driver](#2-install-the-usb-driver) ([macOS](#21-macos) · [Windows](#22-windows))
3. Install the firmware
   - [Route A: flash from the browser](#3a-route-a--flash-from-the-browser-no-toolchain)
   - [Route B: build from source](#3b-route-b--build-from-source) ([macOS](#3b1-macos) · [Windows](#3b2-windows))
4. [First-boot setup](#4-first-boot-setup) (Wi-Fi, OpenSky key, your location)
5. [Using it](#5-using-it)
6. [Updating later](#6-updating-later)
7. [Troubleshooting](#7-troubleshooting)

---

## 1. What you need

- **Board:** Elecrow **CrowPanel Advance 7.0" ESP32-S3** HMI display (800×480, GT911 touch, ESP32-S3 with 16 MB flash and 8 MB PSRAM). Developed and tested on **hardware revision V1.3**.
- **A USB-C cable that carries data.** Many cables are charge-only: the screen lights up, but your computer never sees the board. If in doubt, try another cable.
- **A 2.4 GHz Wi-Fi network.** The ESP32-S3 can't join 5 GHz-only networks.
- **A free OpenSky Network account** for live aircraft data. You'll create it in [step 4](#42-add-your-opensky-api-key).
- **A computer** running macOS 11+ or Windows 10/11.

> [!NOTE]
> Plug the cable into the board's **USB-C programming port** (labelled UART/USB on the CrowPanel), not a power-only socket.

---

## 2. Install the USB driver

The board talks to your computer through a **CH340** USB-to-serial chip. On this board it reports USB ID `1A86:7522`. You need WCH's driver for it on both macOS and Windows.

### 2.1 macOS

1. **Download and install the driver.** Use either of these:
   - **Homebrew:** `brew install --cask wch-ch34x-usb-serial-driver`, or
   - **Manually:** download *CH34XSER_MAC.ZIP* from <https://www.wch-ic.com/downloads/CH34XSER_MAC_ZIP.html>, unzip it and open **CH34xVCPDriver.pkg**.

   The package is built for Intel Macs. On Apple Silicon, macOS may ask you to install **Rosetta 2** first; accept.
2. **Activate it.** Open **Launchpad → CH34xVCPDriver** and click **Install**.
3. **Approve it.** Open **System Settings → General → Login Items & Extensions**. Scroll to **Extensions** and click the ⓘ next to **Driver Extensions**. Turn **CH34xVCPDriver** on, enter your password if asked, and restart if macOS asks.
4. **Check it.** Plug the board in and run this in Terminal:
   ```bash
   ls /dev/cu.*
   ```
   You should see something like **`/dev/cu.wchusbserial3110`**. That's your board's port.

> [!WARNING]
> **The port doesn't appear?** macOS sometimes switches the driver off, especially after an OS update. Run:
> ```bash
> systemextensionsctl list | grep -i wch
> ```
> - `[activated enabled]` means the driver is fine. Check the cable and the USB port, then replug the board.
> - `[activated disabled]` or `[terminating for disable…]` means the driver is off. Switch it back on in **Driver Extensions** (step 3), restart, then replug the board.
> - No output means the driver isn't installed. Repeat steps 1–3.
>
> A `/dev/cu.usbmodem…` port is **not** this board. That name belongs to other devices (Arduinos, for example).

### 2.2 Windows

1. Download **CH341SER.EXE** from <https://www.wch-ic.com/downloads/CH341SER_EXE.html>.
2. Run it and click **INSTALL**. Wait for "Driver install success".
3. Plug the board in, open **Device Manager** and expand **Ports (COM & LPT)**. You should see **USB-SERIAL CH340 (COM5)** or similar. Note the **COM number**: that's your board's port.

> [!TIP]
> If the board shows under *Other devices* with a yellow warning sign, the driver isn't installed. Run CH341SER.EXE again, then unplug and replug the board.

---

## 3A. Route A: flash from the browser (no toolchain)

This uses Espressif's official web flasher, which runs in **Chrome or Edge** on macOS and Windows. Safari and Firefox can't access USB serial ports.

### Download the firmware

Go to the **[latest release](https://github.com/LordWhiteley-UK/flight-radar-esp32/releases/latest)** and download:

| File | Use it for |
|---|---|
| `flight-tracker-v2.1-esp32s3-merged.bin` | **A new or blank board.** One file, flashed at `0x0`. |
| `bootloader.bin`, `partition-table.bin`, `flight-tracker-v2.1-app.bin` | **Updating a board that's already set up.** Keeps your Wi-Fi, OpenSky key and settings. |

> [!IMPORTANT]
> The **merged** file also writes over the settings area (`0x9000`). Flashing it **erases your saved Wi-Fi, OpenSky key and preferences**. That's fine on a new board. For updates, use the three separate files ([section 6](#6-updating-later)).

### Flash it

1. Close anything else that might be using the board's port (Arduino IDE, serial monitors, `idf.py monitor`).
2. Open **<https://espressif.github.io/esptool-js/>** in Chrome or Edge.
3. Set **Baudrate** to **460800**, then click **Connect**.
4. Pick the board's port in the browser's pop-up list:
   - macOS: `cu.wchusbserial…`
   - Windows: `USB-SERIAL CH340 (COMn)`

   The log should report **ESP32-S3** and its MAC address.
5. In the **Program** section, set **Flash Address** to `0x0` and choose **`flight-tracker-v2.1-esp32s3-merged.bin`**.
6. Click **Program**. It takes about 30–60 seconds, and the log ends with *Hash of data verified* / *Leaving…*.
7. Press the board's **RESET** button, or unplug it and plug it back in.

The *Choose a network* screen should appear. Continue with [step 4](#4-first-boot-setup).

> [!TIP]
> **"Failed to connect"?** Put the board in download mode by hand: **hold BOOT, tap RESET, release BOOT**, then click Connect again. After flashing, tap RESET once.

---

## 3B. Route B: build from source

The project uses **ESP-IDF v5.3** (developed on **v5.3.3**). Newer 5.3.x releases should also work, but v5.4+ and v6 are untested.

### 3B.1 macOS

#### Install the prerequisites

```bash
# Homebrew (skip if you already have it): https://brew.sh
brew install cmake ninja dfu-util python3 git
```

#### Install ESP-IDF v5.3.3

```bash
mkdir -p ~/esp && cd ~/esp
git clone -b v5.3.3 --recursive https://github.com/espressif/esp-idf.git
cd esp-idf
./install.sh esp32s3          # downloads the compiler + tools (~10 min)
```

#### Get the code

```bash
mkdir -p ~/workspace && cd ~/workspace
git clone https://github.com/LordWhiteley-UK/flight-radar-esp32.git
cd flight-radar-esp32
```

#### Build and flash

The included **`flash.sh`** loads ESP-IDF, finds the board's port, builds and flashes:

```bash
./flash.sh full      # first time: bootloader + partition table + app
./flash.sh           # later updates: app only (faster, keeps settings)
```

The first build takes 2–4 minutes. Later builds take seconds.

<details>
<summary>Prefer plain <code>idf.py</code>?</summary>

```bash
. ~/esp/esp-idf/export.sh                 # once per Terminal window
cd ~/workspace/flight-radar-esp32/src
idf.py set-target esp32s3                 # first time only
idf.py build
idf.py -p /dev/cu.wchusbserial3110 flash  # your port from section 2.1
idf.py -p /dev/cu.wchusbserial3110 monitor   # serial log; Ctrl-] to quit
```
</details>

### 3B.2 Windows

#### Install ESP-IDF v5.3 with the Windows installer

1. Download the **ESP-IDF Tools Installer** (Online or Offline) from <https://dl.espressif.com/dl/esp-idf/>.
2. Run it and choose **ESP-IDF v5.3.x**. Keep the default install path, or choose one that is short, has **no spaces**, and is **under 90 characters**, such as `C:\Espressif`.
3. Let it install everything it lists: Python, Git, the compilers, CMake and Ninja.
4. On the last page, tick **Run ESP-IDF PowerShell Environment**. Later you can open it from the Start menu under **ESP-IDF 5.3 PowerShell** (or **ESP-IDF 5.3 CMD**).

Espressif's own walkthrough: <https://docs.espressif.com/projects/esp-idf/en/v5.3.3/esp32s3/get-started/windows-setup.html>

#### Get the code, build and flash

Do all of this **in the ESP-IDF PowerShell window**, not a normal PowerShell:

```powershell
cd $HOME
git clone https://github.com/LordWhiteley-UK/flight-radar-esp32.git
cd flight-radar-esp32\src

idf.py set-target esp32s3        # first time only
idf.py build                     # 3-6 minutes the first time
idf.py -p COM5 flash             # your COM number from section 2.2
```

Watch the serial log (optional):

```powershell
idf.py -p COM5 monitor           # Ctrl-] to quit
```

> [!NOTE]
> Keep the repo in a short path without spaces (for example `C:\Users\you\flight-radar-esp32`). Very long or OneDrive-synced paths can break the build.

---

## 4. First-boot setup

### 4.1 Join your Wi-Fi

1. After flashing, the board shows **Choose a network** with the networks it can see.
2. Tap your **2.4 GHz** network, type the password on the on-screen keyboard and tap **Connect**.
3. The radar screen appears. The footer shows **Connected** and the board's **IP address** (for example `192.168.1.50`).

### 4.2 Add your OpenSky API key

OpenSky's API uses **OAuth2 client credentials** (a *client ID* and *client secret*).

1. Create a free account at <https://opensky-network.org/> and log in.
2. Open your **Account** page and create an **API client**. Your browser downloads a small **`.json`** file that holds the client ID and secret. Keep it somewhere private.
3. On a phone or computer **on the same Wi-Fi**, open **`http://<board-ip>/`** (the IP from the footer, for example `http://192.168.1.50/`).
4. Choose the `.json` file on that page. It fills in both boxes. Click **Save & Reboot**.

   Or type them in: open the file in a text editor (TextEdit on macOS, Notepad on Windows) and copy the values after `"clientId"` and `"clientSecret"`, **without the quote marks**. Firmware v2.0 and older has no file button, so use this method there.

The board restarts and, after about 20 seconds, starts drawing aircraft. The *Updated … ago* line in the header shows how fresh the data is.

### 4.3 Set your location

The radar is centred on your receiver location, which defaults to near Southampton, UK.

1. Tap the **⚙ settings** button (top right).
2. Next to **Location**, tap the **✎ pencil**, enter your **latitude** and **longitude** in decimal degrees (for example `51.4700`, `-0.4543`) and tap **Save**.
3. Tap **✕** to go back to the radar.

The airports on the radar and the clock follow this location, anywhere in the world.

### 4.4 Choose local time or UTC

The clock shows the **local time** at your location, including summer time. To change that, go to **Settings → Time zone** and pick **UTC**, which is then marked beside the clock, or a particular time zone. Near a border, check that the place named after *Auto* is in the right zone.

Auto night mode uses the time shown on the clock, so its *From* and *To* times are in UTC if you choose UTC.

---

## 5. Using it

![Main screen](docs/images/radar.png)

**Radar (left)**
- Aircraft are drawn as silhouettes pointing along their heading. Size reflects the aircraft class (light, narrow-body, wide-body), and a rotor symbol marks helicopters.
- Colour shows the aircraft's state (see the legend, top left): climbing, descending, level or on the ground. You can switch to [altitude colours](#display-options).
- **Tap an aircraft** to select it. It gets an amber ring and a tag showing callsign, altitude and speed. When nothing is selected, the nearest airborne aircraft is picked automatically.
- Callsign labels avoid each other and are hidden when there's no space.

**Panel (right)**
- Clock, *N aircraft in range*, and data age.
- **Selected** card: callsign, country, altitude, speed, heading, vertical rate, and **distance and bearing from you**.
- **Range** (10–500 km) and **Refresh** (how often to poll OpenSky) steppers.
- Network status and IP.

### Aircraft type and route

Select an aircraft and its card shows the type (such as *Airbus A320*) and where it is flying from and to. The board looks these up on [adsbdb](https://www.adsbdb.com/) by sending the aircraft's ID and callsign. There is nothing to set up.

- **Route unknown** means the callsign isn't in the database, or its listed route doesn't fit where the aircraft is. This is normal for private and military flights.
- **Route lookup failed** means the site couldn't be reached. The board tries again after a minute.
- If the type isn't known, the card shows the country of registration instead.

### Display options

Open **⚙ Settings → Display**:

![Settings](docs/images/settings.png)

| Option | What it does |
|---|---|
| **Display style** | **Modern** (default), **Night** (green monochrome, dimmed backlight), **Amber** (retro phosphor), **Day** (light, for bright rooms). Changes apply instantly. |
| **Aircraft colours** | **Climb / descend**, or **Altitude** (five bands from <5,000 ft to >35,000 ft). The legend follows your choice. |
| **Auto night mode** | Switches to Night between the **From** and **To** times (30-minute steps, default 22:00–07:00) and back afterwards. Needs the clock to be synced, which happens automatically over Wi-Fi. |
| **Selected aircraft trail** | Draws the selected aircraft's recent track. |

![Display styles](docs/images/styles.png)

**System** settings: imperial/metric units, callsign labels on/off, **airports on/off**, location, change or forget Wi-Fi, time zone (local or UTC), forget the OpenSky key.

### Airports

The radar shows the airports around your location, wherever in the world you are. About 4,000 airports with scheduled airline service are built in, so there's nothing to set up: they follow the **Location** and **Range** you choose. Each appears as a small ring with a bar showing the runway direction, labelled with its code. **Tap inside the faint circle** around an airport to show its full name and distance for a few seconds. Tap there again to select an aircraft at the airport, and keep tapping to step through aircraft that sit on the same spot. Turn airports on or off under **Settings → Show airports**.

At long range, airports that would overlap are thinned out, keeping the major ones. Zoom in to see the rest.

#### Adding a smaller airfield

Airfields without airline flights aren't built in. To add one, edit the small table in **`src/main/airports.c`** and rebuild (Route B). You can copy positions straight from a chart in degrees and decimal minutes:

```c
static const Airport myAirports[] = {
    /* label   name           latitude          longitude        runway */
    { "EGLF", "Farnborough", AP_N(51, 16.5), AP_W(0, 46.6),   60 },   /* RWY 06/24 */
    { 0 }      /* keep this last */
};
```

- `AP_N` / `AP_S` take latitude and `AP_E` / `AP_W` take longitude, as `(degrees, minutes)`. Plain decimals such as `51.4775f, -0.4614f` work too.
- **runway** is the *true* bearing of the main runway (either end, e.g. `75` for runway 08/26), or `-1` to draw just the ring.
- **label** is the text shown on the radar. Keep it short: an ICAO or IATA code, or a short name.

---

## 6. Updating later

All of these update methods **keep your settings**.

- **Browser (Route A):** in the web flasher, add **three** files with **Add File** and flash them together:

  | Flash Address | File |
  |---|---|
  | `0x0` | `bootloader.bin` |
  | `0x8000` | `partition-table.bin` |
  | `0x10000` | `flight-tracker-v2.1-app.bin` |

- **macOS source build:** `git pull && ./flash.sh`
- **Windows source build:** `git pull`, then `idf.py build` and `idf.py -p COM5 app-flash` in the ESP-IDF PowerShell window.

**Factory reset** (erases Wi-Fi, key and preferences): use **Erase Flash** in the web flasher, or run `idf.py -p <port> erase-flash`, then do a full install again.

---

## 7. Troubleshooting

| Symptom | Fix |
|---|---|
| **No port appears** (macOS) | The driver is off or missing. See the warning box in [2.1](#21-macos). Try another (data) cable. |
| **No COM port** (Windows) | Re-run CH341SER.EXE, replug the board, and check Device Manager → Ports. Try another cable or USB port. |
| **"Failed to connect" / "No serial data received"** | Wrong port (on a Mac, make sure it isn't a `usbmodem` port), or the port is in use. Close other serial apps. Or enter download mode by hand: **hold BOOT, tap RESET, release BOOT**, then retry. |
| **Screen stays black after flashing** | The board has no bootloader. Do a **full** install (merged file at `0x0`, `./flash.sh full`, or `idf.py flash`), then press RESET. |
| **"Waiting for OpenSky data" never goes away** | OpenSky key missing or wrong. Re-enter it at `http://<board-ip>/`. To clear a bad key, open `http://<board-ip>/clear` or use **Settings → Forget key**. |
| **Network list is empty / can't join** | Use a 2.4 GHz network. Move the board closer to the router. Use **Settings → Wi-Fi → Change** to retry. |
| **"OpenSky key not accepted"** | The client ID or secret is wrong, often because a quote mark was copied too. Use **Settings → OpenSky API key → Forget key**, then enter it again. |
| **The picture jitters or flickers** | Under **Settings → Screen clock**, step the value up or down until it is steady. 20 MHz is the default; 16 is the next one to try. |
| **Clock shows `--:--`** | The time hasn't synced yet. It needs Wi-Fi and usually syncs within a minute. Auto night mode waits for it. |
| **Clock is an hour (or more) out** | Check your location, or pick the time zone by hand under **Settings → Time zone**. |
| **Night mode doesn't switch on** | Check that **Auto night mode** is on, the clock shows the right time, and the **From/To** times cover the current time. If From equals To, night mode never runs. |
| **An airport doesn't show** | Check that **Show airports** is on and that it's inside the current range. At long range, zoom in: airports close together are thinned out. Airfields without airline flights have to be added by hand (see *Airports* above), with `AP_W` or a negative decimal for west. |
| **Night style is very dim / brightness looks wrong** | Backlight control is written for the CrowPanel **V1.3** controller. Other hardware revisions may need different values in `platform_set_backlight()` (`src/main/platform_esp32.c`). |
| **Windows build fails with path errors** | Move the repo to a short path without spaces, outside OneDrive. |

Still stuck? Open an issue with the serial log from `idf.py -p <port> monitor`.
