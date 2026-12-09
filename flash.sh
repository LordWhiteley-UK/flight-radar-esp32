#!/bin/bash
# flash.sh — build + flash Flight Tracker to the CrowPanel 7" ESP32-S3 (macOS / Linux).
# usage: ./flash.sh            (app-only flash, fast — board already has a bootloader)
#        ./flash.sh full       (bootloader + partitions + app, for a new/erased board)
#        PORT=/dev/cu.xxx ./flash.sh      (pick the serial port yourself)
# Windows: use the idf.py commands in INSTALL.md instead.
set -e
cd "$(dirname "$0")/src"
export IDF_PATH="${IDF_PATH:-$HOME/esp/esp-idf}"
if [ ! -f "$IDF_PATH/export.sh" ]; then
  echo "ESP-IDF not found at $IDF_PATH — see INSTALL.md (or set IDF_PATH)"; exit 1
fi
# some installs need the IDF python env on PATH before export.sh runs
for env in "$HOME"/.espressif/python_env/idf5.3_py*_env; do
  [ -d "$env/bin" ] && export PATH="$env/bin:$PATH" && break
done
source "$IDF_PATH/export.sh" >/dev/null

# The board's USB-serial chip is a CH340: /dev/cu.wchusbserial* (WCH driver)
# or /dev/cu.usbserial-* (Apple driver) on macOS, /dev/ttyUSB* on Linux.
# usbmodem* is NOT auto-picked (other boards, e.g. Arduinos, use that name).
PORT=${PORT:-$(ls /dev/cu.wchusbserial* /dev/cu.usbserial* /dev/ttyUSB* 2>/dev/null | head -1)}
if [ -z "$PORT" ]; then
  echo "ESP32 not found. Serial ports present:"; ls /dev/cu.* /dev/tty* 2>/dev/null | grep -iE "usb|wch|serial"
  echo "Re-plug the board (data cable), or run: PORT=/dev/cu.xxx ./flash.sh"; exit 1
fi
echo "Using $PORT"

[ -f sdkconfig ] || idf.py set-target esp32s3   # first build in a fresh clone
# Serial capture mode (used by the flash agent): if ../.agent/monitor_secs
# exists, skip build/flash and log N seconds of UART output (board resets on
# open), then decode any backtrace addresses against the current ELF.
if [ -f ../.agent/monitor_secs ]; then
  SECS=$(cat ../.agent/monitor_secs); rm -f ../.agent/monitor_secs
  python - "$PORT" "$SECS" > ../.agent/serial.log <<'PY'
import serial, sys, time
s = serial.Serial(sys.argv[1], 115200, timeout=0.2)
s.dtr = False; s.rts = True; time.sleep(0.1); s.rts = False      # pulse EN -> clean boot
t = time.time()
while time.time() - t < float(sys.argv[2]):
    sys.stdout.buffer.write(s.read(4096)); sys.stdout.flush()
PY
  ADDRS=$(grep -aoE "0x4[0-9a-f]{7}" ../.agent/serial.log | sort -u | tr '\n' ' ')
  if [ -n "$ADDRS" ]; then
    echo "==== decoded ====" >> ../.agent/serial.log
    xtensa-esp32s3-elf-addr2line -pfiaC -e build/lvgl_porting.elf $ADDRS >> ../.agent/serial.log 2>&1
  fi
  echo "Monitor done"; exit 0
fi

idf.py build
if [ "$1" = "full" ]; then idf.py -p "$PORT" flash; else idf.py -p "$PORT" app-flash; fi
echo "Flashed OK"
