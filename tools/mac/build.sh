#!/usr/bin/env bash
set -euo pipefail

source "$(dirname "${BASH_SOURCE[0]}")/../game.sh"
TARGET="${1:-mac}"
shift || true
cd "$ROOT"
export CCACHE_DIR="${CCACHE_DIR:-$ROOT/../ccache}" CCACHE_MAXSIZE=6G CCACHE_BASEDIR="$ROOT" CCACHE_NOHASHDIR=1
source tools/mac/queues.sh
SMALL=40
start="$(date +%s)"
if [ -n "${GENERATE:-}" ]; then
  build_queue "translate and build $GAME $TARGET"
  nice -n 10 ../venv/bin/python base/recomp/generate.py "$DISC_DATA/eboot.bin" generated \
    --replaced "$GAME_FOLDER/config/replaced.txt" --patches "$GAME_FOLDER/config/patches.txt" --ordered "$GAME_FOLDER/config/ordered.txt" --jobs 3
fi
python3 tools/configure.py "$TARGET" ${CONFIGURE_ARGS:-}
steps="$(ninja -C "out/$TARGET" -n "$@" | grep -c '^\[' || true)"
if [ "$TARGET" = mac ]; then
  source tools/shaders/library.sh
  library_is_new || steps="$((steps + SMALL + 1))"
fi
if [ "$steps" -gt "$SMALL" ]; then
  build_queue "build $GAME $TARGET"
  jobs="${JOBS:-5}"
else
  [ "$steps" -eq 0 ] || small_queue "small build $GAME $TARGET"
  jobs=2
fi
begun="$(date +%s)"
[ "$TARGET" != mac ] || library_is_new || JOBS="$jobs" build_library
nice -n 10 ninja -C "out/$TARGET" -j "$jobs" "$@"
spent=$(($(date +%s) - begun))
echo "build $TARGET: $steps steps, $spent s, $((begun - start)) s before it"
python3 tools/build_times.py "$TARGET" "$steps" "$jobs" "$spent"
