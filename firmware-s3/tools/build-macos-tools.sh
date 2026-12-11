#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build/host-tools build/host-deps
task_swift_target="${HACHI_SWIFT_TARGET:-$(uname -m)-apple-macos${MACOSX_DEPLOYMENT_TARGET:-14.2}}"
xcrun swiftc -target "$task_swift_target" -O -warnings-as-errors tools/macos/AudioPipe.swift -o build/host-tools/agent-audio-pipe
xcrun swiftc -target "$task_swift_target" -O -warnings-as-errors tools/macos/VoiceKey.swift -o build/host-tools/agent-voice-key
xcrun swiftc -target "$task_swift_target" -O -warnings-as-errors tools/macos/InputMethods.swift -framework AppKit -framework Carbon -o build/host-tools/agent-input-methods
xcrun swiftc -target "$task_swift_target" -O -warnings-as-errors tools/macos/AgentPresence.swift -framework AppKit -o build/host-tools/agent-presence
xcrun swiftc -target "$task_swift_target" -O -warnings-as-errors tools/macos/BLETransport.swift -framework CoreBluetooth \
  -Xlinker -sectcreate -Xlinker __TEXT -Xlinker __info_plist \
  -Xlinker tools/macos/BLETransport-Info.plist -o build/host-tools/agent-ble-transport
task_mmkv_source="${HACHI_MMKV_SOURCE:-$PWD/build/host-deps/MMKV-2.3.0}"
if [[ ! -f "$task_mmkv_source/Core/MMKV.h" ]]; then
  task_mmkv_archive="$PWD/build/host-deps/mmkv-v2.3.0.tar.gz"
  curl --fail --location --output "$task_mmkv_archive" https://codeload.github.com/Tencent/MMKV/tar.gz/refs/tags/v2.3.0
  python3 - "$task_mmkv_archive" <<'PY'
import hashlib,sys
from pathlib import Path
assert hashlib.sha256(Path(sys.argv[1]).read_bytes()).hexdigest()=='99ee71b937cc4c8fe7600babdf4b452e34b36d3899f7c9154ad464b9aab21a5d','MMKV source checksum mismatch'
PY
  tar -xzf "$task_mmkv_archive" -C build/host-deps
fi
# Upstream's generic CMake selects POSIX on Apple. Use its native NSCoding API.
python3 - "$task_mmkv_source/Core/CMakeLists.txt" <<'PY'
from pathlib import Path
import sys
p=Path(sys.argv[1]);s=p.read_text()
if 'if(NOT MMKV_APPLE_NATIVE)' not in s:
 s=s.replace('    add_compile_definitions(FORCE_POSIX)','    if(NOT MMKV_APPLE_NATIVE)\n        add_compile_definitions(FORCE_POSIX)\n    endif()')
if 'target_compile_options(core PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-x>"' not in s:
 s+='\nif(MMKV_APPLE_NATIVE)\n    target_compile_options(core PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-x>" "$<$<COMPILE_LANGUAGE:CXX>:objective-c++>")\nendif()\n'
p.write_text(s)
PY
task_cmake="${HACHI_CMAKE:-cmake}"
if ! command -v "$task_cmake" >/dev/null 2>&1; then
  task_cmake="$HOME/muse-esp32/host-tools/bin/cmake"
fi
"$task_cmake" -S "$task_mmkv_source/Core" -B build/host-deps/mmkv-native -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.10 -DMMKV_APPLE_NATIVE=ON -DCMAKE_CXX_FLAGS= -DCMAKE_OSX_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET:-14.2}"
"$task_cmake" --build build/host-deps/mmkv-native -j 8
xcrun clang++ -std=c++20 -O2 -fobjc-arc -I"$task_mmkv_source/Core" tools/macos/DoubaoSettings.mm build/host-deps/mmkv-native/libcore.a -framework Foundation -lz -o build/host-tools/agent-doubao-settings
