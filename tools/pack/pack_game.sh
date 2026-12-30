#!/usr/bin/env bash
set -euo pipefail

source "$(dirname "${BASH_SOURCE[0]}")/../game.sh"
[ -n "$(find "$DISC_DATA" -name '*.psarc' -print -quit)" ] || { echo "NOT STARTED: no archives in $DISC_DATA, put the whole disc there to pack it again"; exit 1; }
PACK="$ROOT/out/pack/pack"
THREADS="${THREADS:-4}"
source "$ROOT/tools/mac/queues.sh"
build_packer() {
  local lz4
  lz4="${LZ4:-$(brew --prefix lz4)}"
  mkdir -p "${PACK%/*}"
  clang++ -std=c++20 -O2 -I"$ROOT/base" -I"$lz4/include" "$ROOT/tools/pack/pack.cpp" "$lz4/lib/liblz4.a" -o "$PACK"
}
run_queue "pack $GAME"
is_packed() {
  local name="${1##*/}"
  case "$1" in
    */speech/*-mp.psarc) return 1 ;;
    */speech/*-sp.psarc) [ -z "${KEEP_SPEECH:-}" ] || [[ ",$KEEP_SPEECH," == *",${name%-sp.psarc},"* ]] ;;
  esac
}

cd "$DISC_DATA"
find . -type f ! -name eboot.bin | sort | while IFS= read -r entry; do
  if is_packed "$entry"; then echo "$entry"; else echo "not packed: ${entry#./}" >&2; fi
done > "$PACKED_LIST"
built=0
while IFS= read -r entry; do
  file="${entry#./}"
  case "${file##*/}" in $MOVIE_FILES) continue ;; esac
  [ -d "$PACKED/${entry%/*}" ] || mkdir -p "$PACKED/${entry%/*}"
  case "$file" in
    *.psarc)
      [ -e "$PACKED/$file.lz4b" ] && continue
      if [ "$built" = 0 ]; then
        build_packer
        built=1
      fi
      "$PACK" "$file" "$PACKED/$file.part" "$THREADS"
      rm -f "$PACKED/zero-mips.done"
      if [ "${KEEP_FULL_MIPS:-0}" = 1 ]; then
        # Record before publishing so interruption cannot leave an unmarked archive.
        bytes="$(wc -c < "$PACKED/$file.part")"
        printf '%d %s\n' "$bytes" "$file.lz4b" >> "$PACKED/full-mips"
      fi
      mv "$PACKED/$file.part" "$PACKED/$file.lz4b" ;;
    *) cmp -s "$file" "$PACKED/$file" || clone "$file" "$PACKED/$file" ;;
  esac
done < "$PACKED_LIST"
