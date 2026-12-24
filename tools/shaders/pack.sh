#!/usr/bin/env bash
set -euo pipefail

source "$(dirname "${BASH_SOURCE[0]}")/../game.sh"
cd "$ROOT"
export CCACHE_DIR="${CCACHE_DIR:-$ROOT/../ccache}" CCACHE_MAXSIZE=6G CCACHE_BASEDIR="$ROOT" CCACHE_NOHASHDIR=1
export HEAVY_LOCK_DIR="$LOCKS/build.lock" HEAVY_QUEUE_DIR="$LOCKS/build.queue"
source tools/mac/heavy_lock.sh
SDK="$(ls -d "$HOME"/VulkanSDK/*/macOS | tail -1)"
CACHED="-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache"
SMALL=40

build() {
  local folder="$1" target="$2"
  shift 2
  cmake -G Ninja -B "$folder" $CACHED "$@" > "$folder.log"
  [ "$(ninja -C "$folder" -n "$target" | grep -c '^\[' || true)" -le "$SMALL" ] || heavy_lock "build $GAME $target"
  nice -n 5 ninja -C "$folder" -j 3 "$target" | tail -1
}

mkdir -p out
build out/shader gcn_recompiler -S base/third_party/gcn-recompiler -DGCN_BUILD_TOOLS=OFF -DGCN_SPIRV_CROSS_DIR="$SDK/include/spirv_cross"
build out/tools pack -S tools/shaders -DSDK="$SDK" -DRECOMPILER="$ROOT/out/shader/libgcn_recompiler.a"
nice -n 5 out/tools/pack "$USER_DATA/export" out/shaders 3
