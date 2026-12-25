#!/usr/bin/env bash
set -euo pipefail

source "$(dirname "${BASH_SOURCE[0]}")/../game.sh"
cd "$ROOT"
export CCACHE_DIR="${CCACHE_DIR:-$ROOT/../ccache}" CCACHE_MAXSIZE=6G CCACHE_BASEDIR="$ROOT" CCACHE_NOHASHDIR=1
source tools/mac/queues.sh
source tools/shaders/library.sh

FROM=base/gpu/stretch TO=base/gpu/stretch/generated WORK=out/stretch
NAMES="screen.vert easu.frag rcas.frag mako.frag"
small_queue "stretch shaders"
prepare out/tools -S tools/shaders -DSDK="$SDK" -DLZ4="$(brew --prefix lz4)" -DRECOMPILER="$ROOT/out/shader/libgcn_recompiler.a" -DGAME_SHADERS="$GAME_FOLDER/natives/shaders.c"
build out/tools stretch
mkdir -p "$TO" "$WORK"
out/tools/stretch "$TO/switch.h" $(printf "$FROM/%s " $NAMES)
{
  echo "#pragma once"
  for name in $NAMES; do
    { head -1 "$FROM/$name"; cat "$FROM/halves.glsl"; tail -n +2 "$FROM/$name"; } > "$WORK/$name"
    "$SDK/bin/glslangValidator" -V --quiet -S "${name#*.}" "$WORK/$name" -o "$WORK/$name.spv"
    printf '\nconstexpr char %s_text[] = R"metal(' "${name%.*}"
    "$SDK/bin/spirv-cross" "$WORK/$name.spv" --msl --msl-version 20300 --msl-decoration-binding
    echo ')metal";'
  done
} > "$TO/mac.h"
echo "the stretch shaders are in $TO"
