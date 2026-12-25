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
SAVES="${SAVES:-$DATA/$CONTINUED}"
[ -d "$SAVES" ] || { echo "no saves in $SAVES to try Continue with, make them as docs/debugging.md says"; exit 2; }
for elf in "$BUILD"/*.elf; do
  [ ! -f "$elf" ] || python3 tools/stand/same_translator.py "$elf" "$BUILD/shaders.bin" "$BUILD/all.bin" || { echo "NO: do not put this build on the console"; exit 1; }
done
tools/stand/build.sh "$BUILD"
rm -f out/stand/gpu-stop.txt out/stand/gpu-stop.bin
PLAYER="$ROOT/out/stand/player" JUDGED=()
play() {
  local run="$1" scenario="$2" seconds="$3" library="$4" settings="$GAME_FOLDER/scenarios/$5.env"
  local timed=""
  case "$run" in measure | scale) timed=1 ;; esac
  rm -rf "$PLAYER" "out/runs/$NAME-$run"
  mkdir -p "$PLAYER"
  case "$run" in continue | slow) cp -R "$SAVES" "$PLAYER/save" ;; esac
  (
    set -a
    [ ! -f "$settings" ] || source "$settings"
    STAND_SHADERS="$BUILD/shaders.bin" SHADER_LIBRARY="$library" INPUT="$(cat "$GAME_FOLDER/scenarios/$scenario.txt")" GPU_WATCH=0 TIMED="$timed"
    tools/mac/run.sh "$NAME-$run" --seconds "$seconds" -- out/stand/game generated/image.bin
  ) || echo "the run $run ended with $?"
  JUDGED+=("$run=$scenario=$5")
}
judge() { python3 tools/stand/verdict.py "out/runs/$NAME" "$GAME_FOLDER/scenarios" "${JUDGED[@]}"; }
play continue continue 170 "$BUILD/all.bin" continue
play slow continue 170 "$BUILD/all.bin" slow
play town town 200 "$BUILD/all.bin" town
play movie movie 200 "$BUILD/all.bin" movie
play stop stop 60 "$BUILD/all.bin" stop
play whole "$SCENARIO" 100 "$BUILD/all.bin" "$SCENARIO"
echo "the runs no build goes out without:"
judge || true
play scale measure 230 "$BUILD/all.bin" measure-sizes
play sizes sizes 200 "$BUILD/all.bin" sizes
play small "$SCENARIO" 100 none small
play long "$LONG_SCENARIO" 300 "$BUILD/all.bin" "$LONG_SCENARIO"
play plain "$SCENARIO" 100 "$BUILD/all.bin" switches
play measure measure 330 "$BUILD/all.bin" measure
judge
