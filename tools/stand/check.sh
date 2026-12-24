#!/usr/bin/env bash
set -euo pipefail

source "$(dirname "${BASH_SOURCE[0]}")/../game.sh"
cd "$ROOT"
BUILD="${1:-out/shaders}" SECONDS_LONG="${2:-100}"
NAME="stand-$(basename "$BUILD")"
if [ -f "$BUILD/commits.txt" ]; then
  read -r COMMIT _ < "$BUILD/commits.txt"
  git diff --quiet "$COMMIT" -- base "$GAME_FOLDER/natives" || { echo "this folder holds other code than $BUILD, check out $COMMIT first"; exit 2; }
fi
for elf in "$BUILD"/*.elf; do
  [ ! -f "$elf" ] || python3 tools/stand/same_translator.py "$elf" "$BUILD/shaders.bin" || { echo "NO: do not put this build on the console"; exit 1; }
done
STAND_TEXTS="$BUILD/glsl" tools/stand/build.sh
rm -f out/stand/gpu-stop.txt out/stand/gpu-stop.bin
export STAND_SHADERS="$BUILD/shaders.bin" INPUT="${INPUT-$(cat "$GAME_FOLDER/scenarios/$SCENARIO.txt")}" GPU_WATCH=0
tools/mac/run.sh "$NAME" --seconds "$SECONDS_LONG" -- out/stand/game generated/image.bin
python3 tools/stand/verdict.py "out/runs/$NAME/stdout.txt" "$GAME_FOLDER/scenarios/$SCENARIO.stages"
