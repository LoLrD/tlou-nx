#!/usr/bin/env bash
set -euo pipefail

source "$(dirname "${BASH_SOURCE[0]}")/../game.sh"
cd "$ROOT"
export CCACHE_DIR="${CCACHE_DIR:-$ROOT/../ccache}" CCACHE_MAXSIZE=6G CCACHE_BASEDIR="$ROOT" CCACHE_NOHASHDIR=1
source tools/mac/queues.sh
SDK="$(ls -d "$HOME"/VulkanSDK/*/macOS | tail -1)"
CACHED="-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache"

build() {
  local folder="$1" target="$2"
  shift 2
  cmake -G Ninja -B "$folder" $CACHED "$@" > "$folder.log"
  nice -n 10 ninja -C "$folder" -j "${JOBS:-5}" "$target" | tail -1
}

build_queue "pack shaders $GAME"
mkdir -p out
build out/shader gcn_recompiler -S base/third_party/gcn-recompiler -DGCN_BUILD_TOOLS=OFF -DGCN_SPIRV_CROSS_DIR="$SDK/include/spirv_cross"
build out/tools pack -S tools/shaders -DSDK="$SDK" -DRECOMPILER="$ROOT/out/shader/libgcn_recompiler.a" -DGAME_SHADERS="$GAME_FOLDER/natives/shaders.c"
nice -n 10 out/tools/pack "$USER_DATA/export" out/shaders 4
