#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
source "${CONSOLE_ENV:-$HOME/work/gtav/port/tools/mac/console.env}"
CARD="ftp://$SWITCH_IP:${FTP_PORT:-5000}"
HOME_FOLDER="/switch/tlou-nx"

ftp() { curl -sS --connect-timeout 5 --retry 3 --retry-delay 2 --retry-all-errors --user "${FTP_USER:-anonymous}:${FTP_PASS:-}" "$@"; }
names() { ftp --max-time 20 "$CARD$1/" -l | tr -d '\r' | sed 's#.*/##'; }

case "${1:-}" in
  list) names "${2:-$HOME_FOLDER}" ;;
  log)
    TO="$ROOT/out/console/$(date '+%m%d-%H%M%S')"
    mkdir -p "$TO"
    present="$(names "$HOME_FOLDER")"
    for name in log.txt log-before.txt profile.bin; do
      if grep -qx "$name" <<< "$present"; then ftp --max-time 100 "$CARD$HOME_FOLDER/$name" -o "$TO/$name"; fi
    done
    last="$(names /atmosphere/crash_reports | grep '\.log$' | sort | tail -1 || true)"
    [ -z "$last" ] || ftp --max-time 60 "$CARD/atmosphere/crash_reports/$last" -o "$TO/$last"
    ls -la "$TO"
    ;;
  deploy)
    ftp --max-time 600 -T "$ROOT/out/switch/tlou-nx.nro" "$CARD$HOME_FOLDER/tlou-nx.nro"
    size="$(ftp --max-time 20 -I "$CARD$HOME_FOLDER/tlou-nx.nro" | tr -d '\r' | awk '/Content-Length/ {print $2}')"
    [ "$size" = "$(stat -f %z "$ROOT/out/switch/tlou-nx.nro")" ] || { echo "the console holds $size bytes"; exit 1; }
    echo "tlou-nx.nro is on the console, $size bytes"
    ;;
  shaders)
    TO="$ROOT/../data/user/export"
    for name in $(names "$HOME_FOLDER/user/export" 2> /dev/null | grep "\.rec$" || true); do
      [ -e "$TO/$name" ] || { ftp --max-time 30 "$CARD$HOME_FOLDER/user/export/$name" -o "$TO/$name" && echo "$name"; }
    done
    ;;
  shot)
    ALBUM="${ALBUM:-/emuMMC/RAW1/Nintendo/Album}" TO="$ROOT/out/console/shots"
    mkdir -p "$TO"
    day="$ALBUM"
    for depth in 1 2 3; do day="$day/$(names "$day" | sort | tail -1)"; done
    for name in $(names "$day" | grep '\.jpg$' | sort | tail -"${2:-1}"); do ftp --max-time 60 "$CARD$day/$name" -o "$TO/$name" && echo "$TO/$name"; done
    ;;
  put) ftp --max-time 600 -T "${2:?put FILE NAME}" "$CARD$HOME_FOLDER/${3:?put FILE NAME}" ;;
  *) echo "console.sh list [FOLDER] | log | deploy | shaders | shot [COUNT] | put FILE NAME"; exit 2 ;;
esac
