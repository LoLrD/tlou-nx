#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
SYSTEM="$ROOT/../data/CUSA00557/sce_sys"
SOURCE="$ROOT/out/forwarder/nx-hbloader"
LOADER_FROM="${LOADER_FROM:-https://github.com/switchbrew/nx-hbloader.git}"
LOADER_COMMIT="82b95122c5ae8dc059bf23893ba7623c72c86773"

[ -d "$SOURCE/.git" ] || git clone -q "$LOADER_FROM" "$SOURCE"
git -C "$SOURCE" checkout -q --force "$LOADER_COMMIT"

python3 -I - "$SOURCE/source/main.c" "sdmc:/switch/tlou-nx/tlou-nx.nro" <<'PY'
import sys

path, nro = sys.argv[1], sys.argv[2]
text = open(path).read()
edits = [
    ('#define DEFAULT_NRO "sdmc:/hbmenu.nro"', f'#define DEFAULT_NRO "{nro}"'),
    ('static char g_nextNroPath[512];', 'static char g_nextNroPath[512];\nstatic bool g_forwarded;'),
    ("    if (g_nextNroPath[0] == '\\0')\n    {",
     "    if (g_forwarded && g_nextNroPath[0] == '\\0')\n        svcExitProcess();\n\n"
     "    if (g_nextNroPath[0] == '\\0')\n    {"),
    ('    nroEntrypointTrampoline(&entries[0], -1, g_nroAddr);',
     '    g_forwarded = true;\n    nroEntrypointTrampoline(&entries[0], -1, g_nroAddr);'),
]
for old, new in edits:
    if text.count(old) != 1:
        sys.exit(f"nx-hbloader changed: {old!r} not found once")
    text = text.replace(old, new)
open(path, "w").write(text)
PY

docker run --rm -v "$SOURCE:/w" -w /w devkitpro/devkita64:20260219 make -j4 > /dev/null
"${PYTHON:-$HOME/work/nier/port/out/venv/bin/python}" "$ROOT/tools/switch/build_forwarder.py" \
  --loader "$SOURCE/hbl.nso" --nro "$ROOT/out/switch/tlou-nx.nro" --output "$ROOT/out/nsp/tlou-nx.nsp" \
  --process-name tlou-nx --title-id 0100544C4F550000 \
  --title AmericanEnglish "The Last of Us Remastered" "$SYSTEM/icon0.png" \
  --title Russian "Одни из нас. Обновленная версия" "$SYSTEM/icon0_08.png"
