queue() {
  HEAVY_LOCK_DIR="$1/$2.lock"
  HEAVY_QUEUE_DIR="$1/$2.queue"
  source "$ROOT/tools/mac/heavy_lock.sh"
  heavy_lock "$3 (${ROOT##*/})"
}

wait_for_run() {
  HEAVY_OTHER="$LOCKS/heavy.lock"
  ! heavy_other_runs || echo "waiting for the end of $(head -1 "$HEAVY_OTHER/owner" 2> /dev/null)" >&2
  while heavy_other_runs; do sleep 2; done
}

run_queue() {
  HEAVY_FREE_MIN="${RUN_FREE_MIN:-30}"
  queue "$LOCKS" heavy "$1"
}
short_run_queue() {
  HEAVY_FREE_MIN="${RUN_FREE_MIN:-30}"
  small_queue "$1"
}
build_queue() {
  [ -z "${HEAVY_LOCK_HELD:-}" ] || return 0
  queue "$LOCKS" build "$1"
  wait_for_run
}
small_queue() { queue "$ROOT/../locks" small "$1"; }
