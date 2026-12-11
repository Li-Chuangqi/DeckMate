#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
# Local launcher for the already-installed ESP-IDF environment. Does not flash.
source /path/to/local-user/muse-esp32/env.sh
python3 tools/bridge_service.py start --open --port "${1:-/dev/cu.usbmodem1101}"
