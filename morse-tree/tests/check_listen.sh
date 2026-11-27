#!/bin/sh
# Listen playback must not highlight the answer's path on the tree (spec 5.4.3).
set -e
cd "$(dirname "$0")/.."
unzip -o -q morse.hachiapp runtime/app.wasm -d /tmp/morse-un
node gen/render.mjs /tmp/morse-un/runtime/app.wasm '{"5":8}' shots 'trace:tests/listen_playback.trace' >/dev/null
python3 -I -c "
from PIL import Image
px = Image.open('shots/listen_playing.png').convert('RGB').getpixel((490, 130))
amber = abs(px[0]-255) < 12 and abs(px[1]-179) < 12 and abs(px[2]-64) < 16
print('T node pixel', px)
import sys
print('FAIL: path shown during playback' if amber else 'PASS listen hint hidden'); sys.exit(1 if amber else 0)
" 2>&1
