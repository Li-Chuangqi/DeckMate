#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
: "${IDF_PATH:?Source ESP-IDF 6.0.1 export.sh first}"
test -d components/lvgl__lvgl || { echo 'Run tools/prepare_deps.py --cache /path/to/managed_components first'; exit 1; }
test -f assets/manifest.json || python3 tools/prepare_assets.py
export IDF_COMPONENT_MANAGER=0
idf.py -DIDF_TARGET=esp32s3 build
