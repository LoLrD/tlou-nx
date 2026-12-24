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
nice -n 10 out/tools/pack "$USER_DATA/export" out/shaders 4
