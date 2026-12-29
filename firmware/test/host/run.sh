#!/bin/sh
# Gebruik: sh run.sh <map met U8g2 csrc> <map met ArduinoJson/src> <map voor plaatjes>
set -e
cd "$(dirname "$0")"
OUT=$(mktemp -d)
S=../../src
for f in "$1"/*.c $S/qrcodegen.c; do echo "$f"; done | xargs -P4 -I{} sh -c 'gcc -w -O1 -ffunction-sections -fdata-sections -c "$1" -I"$2" -o "$3/$(basename "$1").o"' _ {} "$1" "$OUT"
g++ -std=gnu++17 -g -Wall -Wextra -fsanitize=address,undefined -D_GNU_SOURCE -I. -I$S -I"$1" -I"$2" \
  test_ui.cpp $S/remote_ui.cpp $S/remote_actions.cpp $S/remote_devices.cpp $S/remote_power.cpp $S/remote_options.cpp "$OUT"/*.o -Wl,--gc-sections -o "$OUT/test"
mkdir -p "$3"
"$OUT/test" "$3"
