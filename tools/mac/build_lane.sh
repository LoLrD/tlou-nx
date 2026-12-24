#!/usr/bin/env bash
set -euo pipefail

export HEAVY_LOCK_DIR="$HOME/work/gtav/build.lock" HEAVY_QUEUE_DIR="$HOME/work/gtav/build.queue"
source "$(dirname "${BASH_SOURCE[0]}")/heavy_lock.sh"
heavy_lock "build tlou ${1:?label}"
shift
nice -n 5 "$@"
