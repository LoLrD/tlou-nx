#!/usr/bin/env bash
set -euo pipefail

source "$(dirname "${BASH_SOURCE[0]}")/heavy_lock.sh"
if [ -n "${SHORT:-}" ]; then
  heavy_room "short run tlou" || exit 75
else
  heavy_lock "run tlou ${1:?name}"
fi
python3 "$(dirname "${BASH_SOURCE[0]}")/run_guard.py" "$@"
