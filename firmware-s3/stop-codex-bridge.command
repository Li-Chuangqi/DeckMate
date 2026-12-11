#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
source /path/to/local-user/muse-esp32/env.sh
python3 tools/bridge_service.py stop
