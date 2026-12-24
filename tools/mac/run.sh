#!/usr/bin/env bash
set -euo pipefail

source "$(dirname "${BASH_SOURCE[0]}")/../game.sh"
source "$ROOT/tools/mac/heavy_lock.sh"
if [ -n "${SHORT:-}" ]; then
  heavy_room "short run $GAME" || exit 75
else
  heavy_lock "run $GAME ${1:?name}"
fi
cd "$ROOT"
export GAME_DATA="${GAME_DATA:-$DISC_DATA}" GAME_USER="${GAME_USER:-$USER_DATA}"
[[ " $* " == *" -- "* ]] || set -- "$@" -- "out/mac/$GAME" generated/image.bin
python3 tools/mac/run_guard.py "$@"
