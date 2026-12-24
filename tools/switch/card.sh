#!/usr/bin/env bash
set -euo pipefail

source "$(dirname "${BASH_SOURCE[0]}")/../game.sh"
CARD="$ROOT/out/card/switch/$APP"

missing="$(comm -23 \
  <(cd "$DISC_DATA" && find . -type f ! -name eboot.bin | sort) \
  <(cd "$PACKED" && find . -type f ! -name '*.part' ! -name '*.log' | sed 's/\.lz4b$//' | sort))"
if [ -n "$missing" ]; then
  echo "NOT READY, not packed yet: $(echo "$missing" | wc -l | tr -d ' ') files"
  echo "$missing" | head -5
  exit 1
fi

mkdir -p "$CARD/user"
rm -rf "$CARD/game"
cp -Rc "$PACKED" "$CARD/game"
cp "$ROOT/out/switch/$APP.nro" "$CARD/"
cp "$ROOT/out/nsp/$APP.nsp" "$ROOT/out/card/$TITLE.nsp"
printf 'HEARTBEAT_SECONDS=5\nPRINT_EVERY=60\nPROFILE_SECONDS=10\n' > "$CARD/settings.txt"
(cd "$CARD" && find . -type f -size +4095M)
du -sh "$CARD"
