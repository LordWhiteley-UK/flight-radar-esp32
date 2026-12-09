#!/bin/bash
# flash-agent.sh — lets Claude flash the board and photograph the screen
# unattended. Leave it running in a Terminal window:
#     caffeinate -dims ./tools/flash-agent.sh
#
# It only ever does two fixed things, triggered by a file Claude writes:
#   .agent/request = "flash"  -> ./flash.sh, then a webcam snapshot
#   .agent/request = "snap"   -> webcam snapshot only
# Results: .agent/flash.log, .agent/status, .agent/snap.jpg
cd "$(dirname "$0")/.."
mkdir -p .agent
CAM="EMEET SmartCam C960 4K"
command -v imagesnap >/dev/null || { echo "Installing imagesnap..."; brew install imagesnap; }

snap() { imagesnap -q -d "$CAM" -w 2 .agent/snap.tmp.jpg && mv .agent/snap.tmp.jpg .agent/snap.jpg; }

echo "flash-agent ready (Ctrl-C to stop). Taking a test photo..."
snap && echo "camera OK" || echo "camera FAILED - allow Terminal to use the camera in System Settings > Privacy"
echo "idle $(date +%s)" > .agent/status

while true; do
  if [ -f .agent/request ]; then
    req=$(cat .agent/request); rm -f .agent/request
    case "$req" in
      flash)
        echo "busy flash $(date +%s)" > .agent/status
        echo "[$(date +%T)] flashing..."
        ./flash.sh > .agent/flash.log 2>&1; rc=$?
        echo "[$(date +%T)] flash exit $rc"
        sleep 12; snap
        echo "done flash $rc $(date +%s)" > .agent/status ;;
      snap)
        snap; echo "done snap 0 $(date +%s)" > .agent/status ;;
    esac
  fi
  sleep 2
done
