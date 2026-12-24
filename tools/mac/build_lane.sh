#!/usr/bin/env bash
set -euo pipefail

source "$(dirname "${BASH_SOURCE[0]}")/../game.sh"
export HEAVY_LOCK_DIR="$HOME/work/gtav/build.lock" HEAVY_QUEUE_DIR="$HOME/work/gtav/build.queue"
source "$ROOT/tools/mac/heavy_lock.sh"
heavy_lock "build $GAME ${1:?label}"
shift
nice -n 5 "$@"
