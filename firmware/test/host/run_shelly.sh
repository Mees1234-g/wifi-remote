#!/bin/sh
# Gebruik: sh run_shelly.sh <map met U8g2 csrc> <map met ArduinoJson/src>. Nodig: g++, python3, node en libssl-dev (Linux).
set -e
cd "$(dirname "$0")"
OUT=$(mktemp -d)
S=../../src
g++ -std=gnu++17 -g -Wall -Wextra -fsanitize="${SAN:-address,undefined}" -D_GNU_SOURCE -DSHELLY_PORT=18080 -DHTTPS_PORT=18443 -DSHELLY_NET='"127.0.1."' -I. -I$S -I"$1" -I"$2" \
  test_shelly.cpp $S/remote_shelly.cpp $S/remote_http.cpp $S/remote_vexon.cpp $S/remote_ble.cpp $S/remote_options.cpp $S/remote_actions.cpp $S/remote_devices.cpp -lcrypto -lpthread -o "$OUT/test"
mkfifo "$OUT/in"
python3 shelly_nep.py < "$OUT/in" > "$OUT/log" 2>&1 &
exec 3> "$OUT/in"
until grep -q klaar "$OUT/log"; do sleep 0.1; done
"$OUT/test" "$OUT/ble.json"
node test_script.js "$OUT/ble.json"
g++ -std=gnu++17 -g -w -fsanitize=address,undefined -D_GNU_SOURCE -Iwifi -I. -I$S -I"$1" -I"$2" test_wlan.cpp $S/remote_wlan.cpp -o "$OUT/wlan"
"$OUT/wlan"
