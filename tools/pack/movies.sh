#!/usr/bin/env bash
set -euo pipefail

source "$(dirname "${BASH_SOURCE[0]}")/../game.sh"
FROM="$DISC_DATA/$MOVIES"
TO="$PACKED/$MOVIES"
SHARE="${SHARE:-37}"
LEAST="0.96"
LOOK_AT=2400
case "$(uname)" in
  Darwin) DECODE="-hwaccel videotoolbox" ENCODE="h264_videotoolbox" ;;
  *) DECODE="" ENCODE="libx264 -preset veryfast -threads ${THREADS:-4} -x264-params scenecut=0:weightp=0" ;;
esac

size() { wc -c < "$1" | tr -d ' '; }
frames() { ffprobe -v error -f h264 -count_packets -show_entries stream=nb_read_packets -of csv=p=0 "$1" | head -1 | tr -d ','; }
about() { ffprobe -v error -f h264 -show_entries "stream=$2" -of csv=p=0 "$1" | head -1 | tr -d ','; }

likeness() {
  local first=$(($3 / 2 < LOOK_AT ? $3 / 2 : LOOK_AT))
  local pick="select='between(n,$first,$((first + 60)))'"
  ffmpeg -nostdin -v info $DECODE -r 60 -f h264 -i "$1" $DECODE -r 60 -f h264 -i "$2" \
    -lavfi "[0:v]${pick}[x];[1:v]${pick}[y];[x][y]ssim" -frames:v 60 -f null - 2>&1 | grep -oE "All:[0-9.]+" | tail -1 | cut -d: -f2
}

encode() {
  local from="$FROM/$1" to="$TO/$1" before after like ticks speed level bits
  source "$ROOT/tools/mac/queues.sh"
  build_queue "movie $GAME $1"
  before="$(frames "$from")" ticks="$(about "$from" r_frame_rate)" level="$(about "$from" level)"
  speed="${ticks%/*}/$((${ticks#*/} * 2))"
  bits="$(echo "$(size "$from") * 8 * $SHARE * ($speed) / 100 / $before" | bc)"
  nice -n 10 ffmpeg -nostdin -v error -y $DECODE -r "$speed" -f h264 -i "$from" -fps_mode passthrough \
    -c:v $ENCODE -b:v "$bits" -profile:v high -g 1000000 -bf 0 \
    -bsf:v "h264_metadata=tick_rate=$ticks:level=$level" -f h264 "$to.part" 2> "$to.log"
  after="$(frames "$to.part")"
  like="$(likeness "$to.part" "$from" "$before")"
  if [ "$before" != "$after" ] || [ "$(echo "$like < $LEAST" | bc)" = 1 ]; then
    echo "REFUSED $1: $before frames became $after, likeness $like"
    return 1
  fi
  mv "$to.part" "$to"
  rm -f "$to.log"
  echo "$1: $before frames at $speed, level $level, $(($(size "$from") >> 20)) -> $(($(size "$to") >> 20)) MB, likeness $like"
}

[ -n "$(find "$FROM" -name "$MOVIE_FILES" -print -quit 2> /dev/null)" ] || { echo "NOT STARTED: no movies in $FROM, put the whole disc there to pack them again"; exit 1; }
mkdir -p "$TO"
if [ "${1:-}" = --one ]; then
  encode "$2"
  exit
fi
[ $# -gt 0 ] || set -- $(cd "$FROM" && ls $MOVIE_FILES)
if [ -z "${MOVIE_JOBS:-}" ]; then
  if [ "$(uname)" = Darwin ]; then
    MOVIE_JOBS=1
  else
    MOVIE_JOBS=$(( (${THREADS:-4} + 2) / 4 ))
    [ "$MOVIE_JOBS" -ge 1 ] || MOVIE_JOBS=1
    [ "$MOVIE_JOBS" -le 3 ] || MOVIE_JOBS=3
  fi
fi
if [ "$MOVIE_JOBS" -le 1 ]; then
  for name in "$@"; do
    [ -e "$TO/$name" ] || "${BASH_SOURCE[0]}" --one "$name" || true
  done
else
  if [ -z "${HEAVY_LOCK_HELD:-}" ]; then
    source "$ROOT/tools/mac/queues.sh"
    build_queue "movies $GAME"
    export HEAVY_LOCK_HELD=1
  fi
  PER_JOB=$(( ${THREADS:-4} / MOVIE_JOBS ))
  [ "$PER_JOB" -ge 1 ] || PER_JOB=1
  pids=()
  seen=()
  cleanup() {
    for pid in ${pids[@]+"${pids[@]}"}; do
      kill "$pid" 2> /dev/null || true
    done
    exit 130
  }
  trap cleanup INT TERM
  for name in "$@"; do
    [ ! -e "$TO/$name" ] || continue
    dup=0
    for prev in ${seen[@]+"${seen[@]}"}; do
      if [ "$prev" = "$name" ]; then dup=1; break; fi
    done
    [ "$dup" = 0 ] || continue
    seen+=("$name")
    THREADS="$PER_JOB" "${BASH_SOURCE[0]}" --one "$name" &
    pids+=("$!")
    if [ "${#pids[@]}" -ge "$MOVIE_JOBS" ]; then
      wait "${pids[0]}" || true
      pids=("${pids[@]:1}")
    fi
  done
  for pid in ${pids[@]+"${pids[@]}"}; do
    wait "$pid" || true
  done
  trap - INT TERM
fi
echo "movies are done"
