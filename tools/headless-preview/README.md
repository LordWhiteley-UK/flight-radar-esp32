# Headless preview

Renders the real LVGL UI (same sources as the firmware) to PNG without a
window or a board — used to iterate on the GUI quickly.

```bash
export FT_SRC=$(pwd)/../../src
cmake -S . -B build && cmake --build build -j
./build/headless $FT_SRC/simulator/recordings/sample.json /tmp 1        # radar screen
./build/headless $FT_SRC/simulator/recordings/sample.json /tmp 1 236 204 # + tap at x,y
FT_LIVE=1 ./build/headless ... # also look up the real aircraft type and route (needs curl)
# screens: 1 radar, 2 wifi, 3 settings, 4 location editor, 5 radar + dialogs
```
Output is a PPM; convert with `sips -s format png` (macOS) or Pillow.
