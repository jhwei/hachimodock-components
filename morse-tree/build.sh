#!/bin/sh
# Test, build and validate 莫斯电码树. Pass --publish to also publish it to
# the local Pet Manager component library.
set -e
cd "$(dirname "$0")"
PETUI="${PETUI:-$HOME/.claw-pet/authoring/petui}"
OUT=build/morse-tree.hachiapp
mkdir -p build

echo "== unit tests"
sh tests/run.sh

echo "== build and device replay"
"$PETUI" build src/app.c package "$OUT" --trace game.trace

if [ -n "$HACHIMODOCK_PC" ]; then
  echo "== preview checks"
  cp "$OUT" morse.hachiapp
  trap 'rm -f morse.hachiapp' EXIT
  sh tests/check_tones.sh
  sh tests/check_listen.sh
  sh tests/check_tutorial.sh
else
  echo "== preview checks skipped (set HACHIMODOCK_PC to run them)"
fi

echo "== validate"
"$PETUI" validate "$OUT"

if [ "$1" = "--publish" ]; then
  echo "== publish"
  "$PETUI" publish "$OUT"
fi
echo "built $OUT"
