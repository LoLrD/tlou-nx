#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT/out/switch"
docker run --rm -v "$PWD:/w" -w /w devkitpro/devkita64:20260219 bash -c '
set -e
export PATH=$DEVKITPRO/tools/bin:$DEVKITPRO/devkitA64/bin:$PATH
aarch64-none-elf-g++ -specs=$DEVKITPRO/libnx/switch.specs -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE @objects.txt -o tlou.elf \
  -Wl,--wrap=__libnx_exception_entry -Wl,--wrap=_sbrk_r -Wl,-Map,tlou.map -L$DEVKITPRO/portlibs/switch/lib -L$DEVKITPRO/libnx/lib -lavcodec -lswresample -lavutil -ldav1d -lz -ldeko3d -lnx -lm
nacptool --create "The Last of Us" "LoLrD" "0.0.1" tlou.nacp
elf2nro tlou.elf tlou.nro --icon=$DEVKITPRO/libnx/default_icon.jpg --nacp=tlou.nacp
'
ls -la tlou.nro
