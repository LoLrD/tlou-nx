#!/usr/bin/env bash
set -euo pipefail

source "$(dirname "${BASH_SOURCE[0]}")/heavy_lock.sh"
heavy_lock "run tlou ${1:?name}"
python3 "$(dirname "${BASH_SOURCE[0]}")/run_guard.py" "$@"
