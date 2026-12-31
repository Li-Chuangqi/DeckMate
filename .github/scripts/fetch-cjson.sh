#!/usr/bin/env bash
# Fetch the pinned Espressif cJSON component used by firmware-s3 C state tests.
# firmware-s3/components/ is gitignored and normally prepared from an ESP-IDF cache.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
DEST="$ROOT/firmware-s3/components/espressif__cjson"
URL="https://components-file.espressif.com/components/espressif/cjson/1.7.19~2/espressif__cjson-v1.7.19_2.zip"
SHA256="2e13f18fa612d85eeec4001dee87b246beac64cf019bc28d4c4e2e1910adc7f1"
VERSION_LINE="version: 1.7.19~2"

if [[ -e "$DEST" ]]; then
  echo "Refusing to overwrite existing $DEST" >&2
  exit 1
fi

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

curl --fail --location --silent --show-error --output "$TMP/cjson.zip" "$URL"
echo "$SHA256  $TMP/cjson.zip" | sha256sum --check --strict

mkdir -p "$DEST"
python3 - "$TMP/cjson.zip" "$DEST" <<'PY'
import sys, zipfile
from pathlib import Path
archive, dest = sys.argv[1], Path(sys.argv[2])
with zipfile.ZipFile(archive) as zf:
    zf.extractall(dest)
needed = dest / "cJSON" / "cJSON.c"
header = dest / "cJSON" / "cJSON.h"
yml = dest / "idf_component.yml"
missing = [str(p) for p in (needed, header, yml) if not p.is_file()]
if missing:
    raise SystemExit("cJSON archive missing: " + ", ".join(missing))
PY

if ! grep -Fxq "$VERSION_LINE" "$DEST/idf_component.yml"; then
  echo "Unexpected cJSON component version in $DEST/idf_component.yml" >&2
  exit 1
fi

echo "Prepared $DEST ($VERSION_LINE)"
