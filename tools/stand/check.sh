#!/usr/bin/env bash
set -euo pipefail

source "$(dirname "${BASH_SOURCE[0]}")/../game.sh"
cd "$ROOT"
BUILD="${1:-out/shaders}"
NAME="stand-$(basename "$BUILD")"
if [ -f "$BUILD/commits.txt" ]; then
  read -r COMMIT _ < "$BUILD/commits.txt"
  git diff --quiet "$COMMIT" -- base "$GAME_FOLDER/natives" || { echo "this folder holds other code than $BUILD, check out $COMMIT first"; exit 2; }
fi
for elf in "$BUILD"/*.elf; do
  [ ! -f "$elf" ] || python3 tools/stand/same_translator.py "$elf" "$BUILD/shaders.bin" "$BUILD/all.bin" || { echo "NO: do not put this build on the console"; exit 1; }
done
tools/stand/build.sh "$BUILD"
rm -f out/stand/gpu-stop.txt out/stand/gpu-stop.bin
play() {
  local scenario="$GAME_FOLDER/scenarios/$2"
  (
    set -a
    [ ! -f "$scenario.env" ] || source "$scenario.env"
    STAND_SHADERS="$BUILD/shaders.bin" SHADER_LIBRARY="$4" INPUT="$(cat "$scenario.txt")" GPU_WATCH=0
    tools/mac/run.sh "$NAME-$1" --seconds "$3" -- out/stand/game generated/image.bin
  )
}
play whole "$SCENARIO" 100 "$BUILD/all.bin"
play small "$SCENARIO" 100 none
play long "$LONG_SCENARIO" 300 "$BUILD/all.bin"
python3 tools/stand/verdict.py "out/runs/$NAME" "$GAME_FOLDER/scenarios/$SCENARIO.stages" "$GAME_FOLDER/scenarios/$LONG_SCENARIO.stages"
