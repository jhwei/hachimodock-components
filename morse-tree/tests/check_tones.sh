#!/bin/sh
# Keyed dits/dahs must use the same element length as listen playback (speed setting).
set -e
cd "$(dirname "$0")/.."
mkdir -p shots
unzip -o -q morse.hachiapp runtime/app.wasm -d /tmp/morse-un
W=/tmp/morse-un/runtime/app.wasm
check() { # save-json expected-dit expected-dah label
  out=$(node gen/render.mjs $W "$1" shots 'f:2,k:a,k:left,w:900,k:right' | tail -1)
  echo "$out" | python3 -I -c "
import json,sys
d=json.loads(sys.stdin.read()); ms=[t['ms'] for t in d.get('toneList',[])]
want=[$2,$3]
print('$4', ms, 'want', want)
sys.exit(0 if ms==want else 1)"
}
check '{"5":8}' 160 480 slow
check '{"5":9}' 110 330 medium
check '{"5":10}' 80 240 fast
echo "PASS tones"
