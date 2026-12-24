#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
DATA="$ROOT/../data/CUSA00557"
CARD="$ROOT/out/card/switch/tlou"
mkdir -p "$CARD/game" "$CARD/user"
cp "$ROOT/out/switch/tlou.nro" "$ROOT/out/shaders/shaders.bin" "$ROOT/generated/image.bin" "$CARD/"
printf 'HEARTBEAT_SECONDS=5\nPRINT_EVERY=60\n' > "$CARD/settings.txt"
while read -r file; do
  mkdir -p "$CARD/game/$(dirname "$file")"
  [ -e "$CARD/game/$file" ] || cp -c "$DATA/$file" "$CARD/game/$file"
done < "$ROOT/games/tlou/config/card_files.txt"
du -sh "$CARD"
