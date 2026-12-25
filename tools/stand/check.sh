#!/usr/bin/env bash
set -euo pipefail

source "$(dirname "${BASH_SOURCE[0]}")/../game.sh"
cd "$ROOT"
BUILD="${1:-out/shaders}"
NAME="stand-$(basename "$BUILD")"
AT_ONCE="${AT_ONCE:-2}" PART="${2:-all}"
RUNS="${*:2}"
if [ -f "$BUILD/commits.txt" ]; then
  read -r COMMIT _ < "$BUILD/commits.txt"
  git diff --quiet "$COMMIT" -- base "$GAME_FOLDER/natives" || { echo "this folder holds other code than $BUILD, check out $COMMIT first"; exit 2; }
fi
SAVES="${SAVES:-$DATA/$CONTINUED}"
[ -d "$SAVES" ] || { echo "no saves in $SAVES to try Continue with, make them as docs/debugging.md says"; exit 2; }
for elf in "$BUILD"/*.elf; do
  [ ! -f "$elf" ] || python3 tools/stand/same_translator.py "$elf" "$BUILD/shaders.bin" "$BUILD/all.bin" || { echo "NO: do not put this build on the console"; exit 1; }
done
[ "$PART" = rest ] || tools/stand/build.sh "$BUILD"
asked() {
  case "$1" in
    continue | slow) echo "continue 170 $BUILD/all.bin $1" ;;
    town | movie | sizes) echo "$1 200 $BUILD/all.bin $1" ;;
    stop) echo "stop 60 $BUILD/all.bin stop" ;;
    whole) echo "$SCENARIO 100 $BUILD/all.bin $SCENARIO" ;;
    small) echo "$SCENARIO 100 none small" ;;
    plain) echo "$SCENARIO 100 $BUILD/all.bin switches" ;;
    long) echo "$LONG_SCENARIO 300 $BUILD/all.bin $LONG_SCENARIO" ;;
    scale) echo "measure 230 $BUILD/all.bin measure-sizes" ;;
    measure) echo "measure 330 $BUILD/all.bin measure" ;;
  esac
}
play() {
  local run="$1" folder="out/stand/runs/$1" timed="" scenario seconds library settings
  read -r scenario seconds library settings <<< "$(asked "$run")"
  settings="$GAME_FOLDER/scenarios/$settings.env"
  case "$run" in measure | scale) timed=1 ;; esac
  rm -rf "$folder" "out/runs/$NAME-$run"
  mkdir -p "$folder/player"
  case "$run" in
    continue | slow) cp -R "$SAVES" "$folder/player/save" ;;
    whole | small | plain | stop) cp -R "$USER_DATA/save" "$folder/player/save" ;;
  esac
  (
    set -a
    [ ! -f "$settings" ] || source "$settings"
    STAND_FOLDER="$folder" GAME_USER="$ROOT/$folder/player" STAND_SHADERS="$BUILD/shaders.bin" SHADER_LIBRARY="$library" INPUT="$(cat "$GAME_FOLDER/scenarios/$scenario.txt")" GPU_WATCH=0 TIMED="$timed"
    tools/mac/run.sh "$NAME-$run" --seconds "$seconds" -- out/stand/game generated/image.bin
  ) || echo "the run $run ended with $?"
}
together() {
  local at_once="$1"
  shift
  HEAVY_FREE_MIN=$((20 + 10 * at_once)) tools/mac/heavy.sh "run $GAME $NAME $*" xargs -n 1 -P "$at_once" bash -c 'play "$1"' play <<< "$*"
}
judge() {
  local run scenario seconds library settings judged=()
  for run in "$@"; do
    read -r scenario seconds library settings <<< "$(asked "$run")"
    judged+=("$run=$scenario=$settings")
  done
  python3 tools/stand/verdict.py "out/runs/$NAME" "$GAME_FOLDER/scenarios" "${judged[@]}"
}
export BUILD NAME SAVES USER_DATA ROOT GAME_FOLDER SCENARIO LONG_SCENARIO
export -f asked play
NEEDED="continue slow town movie stop whole"
case "$PART" in
  all | needed | rest) ;;
  *)
    together "$AT_ONCE" $RUNS
    judge $RUNS
    exit
    ;;
esac
if [ "$PART" != rest ]; then
  together "$AT_ONCE" $NEEDED
  echo "the runs no build goes out without:"
  judge $NEEDED || true
fi
[ "$PART" != needed ] || exit 0
together "$AT_ONCE" long sizes small plain
together 1 scale
together 1 measure
judge $NEEDED long sizes small plain scale measure
