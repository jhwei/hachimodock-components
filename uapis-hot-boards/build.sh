#!/bin/sh
# Generate, pack and validate 多源热榜. Pass --publish to also publish it to
# the local Pet Manager component library.
set -e
cd "$(dirname "$0")"
PETUI="${PETUI:-$HOME/.claw-pet/authoring/petui}"
OUT=build/uapis-hot-boards.hachiapp
mkdir -p build

echo "== generate package/ from gen/make.py"
python3 -I gen/make.py package
if ! git diff --quiet -- package 2>/dev/null; then
  echo "note: package/ changed after generation; commit it together with gen/make.py"
fi

echo "== pack"
"$PETUI" pack package "$OUT"

echo "== validate"
"$PETUI" validate "$OUT"

if [ "$1" = "--publish" ]; then
  echo "== publish"
  "$PETUI" publish "$OUT"
fi
echo "built $OUT"
