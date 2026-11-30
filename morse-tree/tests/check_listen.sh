#!/bin/sh
# Listen playback must not highlight the answer's path on the tree (spec 5.4.3).
set -e
cd "$(dirname "$0")/.."
mkdir -p shots
unzip -o -q morse.hachiapp runtime/app.wasm -d /tmp/morse-un
node gen/render.mjs /tmp/morse-un/runtime/app.wasm '{"5":8}' shots 'trace:tests/listen_playback.trace' >/dev/null
python3 -I -c "
from PIL import Image
im = Image.open('shots/listen_playing.png').convert('RGB')
is_amber = lambda px: abs(px[0]-255) < 12 and abs(px[1]-179) < 12 and abs(px[2]-64) < 16
pxs = [im.getpixel(p) for p in ((150, 122), (470, 122))]
amber = any(is_amber(px) for px in pxs)
print('E/T node pixels', pxs)
import sys
print('FAIL: path shown during playback' if amber else 'PASS listen hint hidden'); sys.exit(1 if amber else 0)
" 2>&1
