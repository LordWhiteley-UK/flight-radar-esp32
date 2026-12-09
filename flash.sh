#!/bin/bash
# flash.sh — build + flash Flight Tracker to the Elecrow 7" ESP32-S3 (macOS).
# usage: ./flash.sh            (app-only flash, fast — board already has a bootloader)
#        ./flash.sh full       (bootloader + partitions + app, for a new/erased board)
set -e
cd "$(dirname "$0")/src"
export IDF_PATH="$HOME/esp/esp-idf"
export PATH="$HOME/.espressif/python_env/idf5.3_py3.10_env/bin:$PATH"
source "$IDF_PATH/export.sh" >/dev/null

# The Elecrow board's USB-serial chip is a CH340: wchusbserial* (WCH driver)
# or usbserial-* (Apple driver). usbmodem* is NOT auto-picked: on this Mac it
# is the Arduino UNO Q. Override with PORT=/dev/cu.xxx ./flash.sh if needed.
PORT=${PORT:-$(ls /dev/cu.wchusbserial* /dev/cu.usbserial* 2>/dev/null | head -1)}
if [ -z "$PORT" ]; then
  echo "ESP32 not found. Serial ports present:"; ls /dev/cu.* 2>/dev/null
  echo "Re-plug the board (data cable), or run: PORT=/dev/cu.xxx ./flash.sh"; exit 1
fi
echo "Using $PORT"

[ -f sdkconfig ] || idf.py set-target esp32s3   # first build in a fresh clone
idf.py build
if [ "$1" = "full" ]; then idf.py -p "$PORT" flash; else idf.py -p "$PORT" app-flash; fi
echo "Flashed OK"
