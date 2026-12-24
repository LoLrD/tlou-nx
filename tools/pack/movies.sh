#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
FROM="$ROOT/../data/CUSA00557/build/ps4/main/movie1"
TO="$ROOT/../data/packed/build/ps4/main/movie1"
LEAST="0.96"
SETTINGS="keyint=1000000:min-keyint=60:bframes=3:b-pyramid=normal:ref=3:open-gop=0"
export HEAVY_LOCK_DIR="$HOME/work/gtav/build.lock" HEAVY_QUEUE_DIR="$HOME/work/gtav/build.queue"

frames() { ffprobe -v error -f h264 -count_packets -show_entries stream=nb_read_packets -of csv=p=0 "$1" | head -1; }

likeness() {
  local first=$(($3 / 2))
  ffmpeg -nostdin -v info -f h264 -i "$1" -f h264 -i "$2" -lavfi "[0:v]select='between(n,$first,$((first + 60)))'[x];[1:v]select='between(n,$first,$((first + 60)))'[y];[x][y]ssim" \
    -frames:v 60 -f null - 2>&1 | grep -oE "All:[0-9.]+" | tail -1 | cut -d: -f2
}

encode() {
  local from="$FROM/$1" to="$TO/$1" before after like
  source "$ROOT/tools/mac/heavy_lock.sh"
  heavy_lock "movie tlou $1"
  nice -n 10 ffmpeg -nostdin -v error -y -threads 6 -f h264 -i "$from" -fps_mode passthrough -c:v libx264 -threads 6 -preset veryfast -crf 18 -profile:v high -level 4.2 -pix_fmt yuv420p \
    -x264-params "$SETTINGS" -f h264 "$to.part" 2> "$to.log"
  before="$(frames "$from")" after="$(frames "$to.part")"
  like="$(likeness "$to.part" "$from" "$before")"
  if [ "$before" != "$after" ] || [ "$(echo "$like < $LEAST" | bc)" = 1 ]; then
    echo "REFUSED $1: $before frames became $after, likeness $like"
    return 1
  fi
  mv "$to.part" "$to"
  rm -f "$to.log"
  echo "$1: $before frames, $(($(stat -f %z "$from") >> 20)) -> $(($(stat -f %z "$to") >> 20)) MB, likeness $like"
}

mkdir -p "$TO"
[ $# -gt 0 ] || set -- $(cd "$FROM" && ls *.bsf)
for name in "$@"; do
  [ -e "$TO/$name" ] || (encode "$name") || true
done
echo "movies are done"
