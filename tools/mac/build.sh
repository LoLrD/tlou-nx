#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
TARGET="${1:-mac}"
shift || true
cd "$ROOT"
export CCACHE_DIR="${CCACHE_DIR:-$HOME/work/tlou/ccache}" CCACHE_MAXSIZE=6G CCACHE_BASEDIR="$ROOT"
export HEAVY_LOCK_DIR="$HOME/work/gtav/build.lock" HEAVY_QUEUE_DIR="$HOME/work/gtav/build.queue"
source tools/mac/heavy_lock.sh
SMALL=40
start="$(date +%s)"
if [ -n "${GENERATE:-}" ]; then
  nice -n 5 ../venv/bin/python base/recomp/generate.py ../data/CUSA00557/eboot.bin generated \
    --replaced games/tlou/config/replaced.txt --patches games/tlou/config/patches.txt --ordered games/tlou/config/ordered.txt --jobs 3
fi
python3 tools/configure.py "$TARGET" ${CONFIGURE_ARGS:-}
steps="$(ninja -C "out/$TARGET" -n "$@" | grep -c '^\[' || true)"
if [ "$steps" -gt "$SMALL" ]; then
  heavy_lock "build tlou $TARGET"
  jobs="${JOBS:-4}"
else
  heavy_room "small build tlou" || exit 75
  jobs=2
fi
begun="$(date +%s)"
nice -n 5 ninja -C "out/$TARGET" -j "$jobs" "$@"
spent=$(($(date +%s) - begun))
echo "build $TARGET: $steps steps, $spent s, $((begun - start)) s before it"
python3 tools/build_times.py "$TARGET" "$steps" "$jobs" "$spent"
