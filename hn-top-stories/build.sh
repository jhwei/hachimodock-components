#!/bin/sh
# Build and validate Hacker News 热门. Pass --publish to also publish it to
# the local Pet Manager component library.
set -e
cd "$(dirname "$0")"
PETUI="${PETUI:-$HOME/.claw-pet/authoring/petui}"
OUT=build/hn-top-stories.hachiapp
mkdir -p build

echo "== build and device replay"
"$PETUI" build app.c package "$OUT" --trace game.trace

echo "== validate"
"$PETUI" validate "$OUT"

if [ "$1" = "--publish" ]; then
  echo "== publish"
  "$PETUI" publish "$OUT"
fi
echo "built $OUT"
