#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
SOURCE="$ROOT/../data/CUSA00557"
DATA="$ROOT/../data/packed"
CARD="$ROOT/out/card/switch/tlou-nx"

missing="$(comm -23 \
  <(cd "$SOURCE" && find . -type f ! -name eboot.bin | sort) \
  <(cd "$DATA" && find . -type f ! -name '*.part' ! -name '*.log' | sed 's/\.lz4b$//' | sort))"
if [ -n "$missing" ]; then
  echo "NOT READY, not packed yet: $(echo "$missing" | wc -l | tr -d ' ') files"
  echo "$missing" | head -5
  exit 1
fi

mkdir -p "$CARD/user"
rm -rf "$CARD/game"
cp -Rc "$DATA" "$CARD/game"
cp "$ROOT/out/switch/tlou-nx.nro" "$CARD/"
cp "$ROOT/out/nsp/tlou-nx.nsp" "$ROOT/out/card/The Last of Us Remastered.nsp"
printf 'HEARTBEAT_SECONDS=5\nPRINT_EVERY=60\nPROFILE_SECONDS=10\n' > "$CARD/settings.txt"
(cd "$CARD" && find . -type f -size +4095M)
du -sh "$CARD"
