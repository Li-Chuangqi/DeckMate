#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build/host-tests
clang -std=c11 -Wall -Wextra -Werror -Wno-deprecated-declarations -g -fsanitize=address,undefined \
  -DCJSON_NESTING_LIMIT=32 -Imain -Icomponents/espressif__cjson/cJSON \
  tests/state_test.c main/state.c components/espressif__cjson/cJSON/cJSON.c \
  -lm -o build/host-tests/state-test
build/host-tests/state-test
clang -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined \
  -Imain tests/touch_test.c main/touch_state.c -o build/host-tests/touch-test
clang -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined \
  -Imain tests/adpcm_test.c main/adpcm.c -o build/host-tests/adpcm-test
build/host-tests/adpcm-test
build/host-tests/touch-test
node --test tools/agent-catalog.test.cjs tools/workbuddy-hook.test.cjs tools/grok-cache.test.cjs tools/agent-monitor.test.cjs tools/codex-live-quota.test.cjs tools/agent-presence.test.cjs tools/codex-monitor.test.cjs
python3 -m unittest discover -s tests -p 'test_*.py'
