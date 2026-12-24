#!/usr/bin/env bash
set -euo pipefail

source "$(dirname "${BASH_SOURCE[0]}")/../game.sh"
cd "$ROOT"
export CCACHE_DIR="${CCACHE_DIR:-$ROOT/../ccache}" CCACHE_MAXSIZE=6G CCACHE_BASEDIR="$ROOT" CCACHE_NOHASHDIR=1
source tools/mac/queues.sh
source tools/shaders/library.sh

build_queue "pack shaders $GAME"
mkdir -p out
build_library
prepare out/tools -S tools/shaders -DSDK="$SDK" -DRECOMPILER="$ROOT/out/shader/libgcn_recompiler.a" -DGAME_SHADERS="$GAME_FOLDER/natives/shaders.c"
build out/tools pack
STATES="$GAME_FOLDER/shaders/states.xz"
LAYOUTS="$GAME_FOLDER/shaders/layouts.txt"
FORESEEN=out/shaders/foreseen
WANTED="${SHADER_LEVELS:-every level}"
mkdir -p "$FORESEEN"
if [ -f "$STATES" ] && { [ "$(cat "$FORESEEN/done" 2>/dev/null)" != "$WANTED" ] || [ -n "$(find "$STATES" "$LAYOUTS" out/tools/foresee -newer "$FORESEEN/done")" ]; }; then
  [ -d "$PACKED" ] || PACKED="$DISC_DATA"
  find "$FORESEEN" -name "*.rec" -delete
  nice -n 10 python3 tools/shaders/foresee.py "$STATES" "$PACKED" out/shaders/jobs.bin ${SHADER_LEVELS:-}
  nice -n 10 out/tools/foresee out/shaders/jobs.bin "$FORESEEN" 4 "$LAYOUTS"
  rm out/shaders/jobs.bin
  echo "$WANTED" > "$FORESEEN/done"
fi
nice -n 10 out/tools/pack out/shaders 4 "$USER_DATA/export" "$FORESEEN"
