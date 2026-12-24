#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
TARGET="${1:-mac}"
shift || true
cd "$ROOT"
if [ "${WAIT_FOR_LANE:-1}" = 1 ]; then
  export HEAVY_LOCK_DIR="$HOME/work/gtav/build.lock" HEAVY_QUEUE_DIR="$HOME/work/gtav/build.queue"
  source tools/mac/heavy_lock.sh
  heavy_lock "build tlou $TARGET"
fi
export CCACHE_DIR="${CCACHE_DIR:-$HOME/work/tlou/ccache}" CCACHE_MAXSIZE=6G CCACHE_BASEDIR="$ROOT"
start="$(date +%s)"
python3 tools/configure.py "$TARGET" ${CONFIGURE_ARGS:-}
nice -n 5 ninja -C "out/$TARGET" -j "${JOBS:-4}" "$@"
echo "build $TARGET: $(($(date +%s) - start)) s"
