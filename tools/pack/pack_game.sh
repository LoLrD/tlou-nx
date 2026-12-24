#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
FROM="$ROOT/../data/CUSA00557"
TO="$ROOT/../data/packed"
PACK="$ROOT/out/pack/pack"
THREADS="${THREADS:-4}"
LZ4="$(brew --prefix lz4)"
source "$ROOT/tools/mac/heavy_lock.sh"
mkdir -p "$(dirname "$PACK")"
clang++ -std=c++20 -O2 -I"$ROOT/base" -I"$LZ4/include" "$ROOT/tools/pack/pack.cpp" "$LZ4/lib/liblz4.a" -o "$PACK"
heavy_lock "pack tlou"
cd "$FROM"
find . -type f ! -name eboot.bin ! -name '*.bsf' | sed 's#^\./##' | while read -r file; do
  mkdir -p "$TO/$(dirname "$file")"
  case "$file" in
    *.psarc)
      [ -e "$TO/$file.lz4b" ] && continue
      "$PACK" "$file" "$TO/$file.part" "$THREADS"
      mv "$TO/$file.part" "$TO/$file.lz4b" ;;
    *) cp -c "$file" "$TO/$file" ;;
  esac
done
