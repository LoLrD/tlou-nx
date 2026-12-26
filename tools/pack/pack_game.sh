#!/usr/bin/env bash
set -euo pipefail

source "$(dirname "${BASH_SOURCE[0]}")/../game.sh"
[ -n "$(find "$DISC_DATA" -name '*.psarc' -print -quit)" ] || { echo "NOT STARTED: no archives in $DISC_DATA, put the whole disc there to pack it again"; exit 1; }
PACK="$ROOT/out/pack/pack"
THREADS="${THREADS:-4}"
LZ4="${LZ4:-$(brew --prefix lz4)}"
source "$ROOT/tools/mac/queues.sh"
mkdir -p "$(dirname "$PACK")"
clang++ -std=c++20 -O2 -I"$ROOT/base" -I"$LZ4/include" "$ROOT/tools/pack/pack.cpp" "$LZ4/lib/liblz4.a" -o "$PACK"
run_queue "pack $GAME"
cd "$DISC_DATA"
find . -type f ! -name eboot.bin | sort > "$PACKED_LIST"
find . -type f ! -name eboot.bin ! -name "$MOVIE_FILES" | sed 's#^\./##' | while read -r file; do
  mkdir -p "$PACKED/$(dirname "$file")"
  case "$file" in
    *.psarc)
      [ -e "$PACKED/$file.lz4b" ] && continue
      "$PACK" "$file" "$PACKED/$file.part" "$THREADS"
      mv "$PACKED/$file.part" "$PACKED/$file.lz4b" ;;
    *) clone "$file" "$PACKED/$file" ;;
  esac
done
