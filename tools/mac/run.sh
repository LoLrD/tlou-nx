#!/usr/bin/env bash
set -euo pipefail

source "$(dirname "${BASH_SOURCE[0]}")/../game.sh"
source "$ROOT/tools/mac/queues.sh"
if [ -n "${SHORT:-}" ]; then
  small_queue "short run $GAME"
else
  run_queue "run $GAME ${1:?name}"
fi
cd "$ROOT"
[ -d "$PACKED" ] || PACKED="$DISC_DATA"
export GAME_DATA="${GAME_DATA:-$PACKED}" GAME_USER="${GAME_USER:-$USER_DATA}"
[[ " $* " == *" -- "* ]] || set -- "$@" -- "out/mac/$GAME" generated/image.bin
python3 tools/mac/run_guard.py "$@"
