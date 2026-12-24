queue() {
  HEAVY_LOCK_DIR="$1/$2.lock"
  HEAVY_QUEUE_DIR="$1/$2.queue"
  source "$ROOT/tools/mac/heavy_lock.sh"
  heavy_lock "$3 (${ROOT##*/})"
}

run_queue() { queue "$LOCKS" heavy "$1"; }
build_queue() { queue "$LOCKS" build "$1"; }
small_queue() { queue "$ROOT/../locks" small "$1"; }
