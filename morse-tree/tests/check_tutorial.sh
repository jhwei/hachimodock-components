#!/bin/sh
# First launch: SOS tutorial teaches how to end a letter, then saves slot 5 = 8 and opens the menu.
set -e
cd "$(dirname "$0")/.."
mkdir -p shots
unzip -o -q morse.hachiapp runtime/app.wasm -d /tmp/morse-un
out=$(node gen/render.mjs /tmp/morse-un/runtime/app.wasm '{}' shots 'trace:tests/tutorial.trace')
echo "$out" | grep '^L9 ' | grep -q '好！停一下，或按下键' || { echo "FAIL: no end-letter hint after S code"; exit 1; }
echo "$out" | tail -2 | head -1 | grep -q '莫斯电码树' || { echo "FAIL: not in menu after SOS"; exit 1; }
echo "$out" | tail -1 | grep -q '"saves":\[\[5,8\]\]' || { echo "FAIL: tutorial flag not saved"; exit 1; }
echo "PASS tutorial"
