#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
mkdir -p "$ROOT/out/switch/inside"
cp -c "$ROOT/generated/image.bin" "$ROOT/out/shaders/shaders.bin" "$ROOT/out/switch/inside/"
cd "$ROOT/out/switch"
sips -s format jpeg -s formatOptions 90 -z 256 256 "$ROOT/../data/CUSA00557/sce_sys/icon0.png" --out icon.jpg > /dev/null
docker run --rm -v "$PWD:/w" -w /w devkitpro/devkita64:20260219 bash -c '
set -e
export PATH=$DEVKITPRO/tools/bin:$DEVKITPRO/devkitA64/bin:$PATH
aarch64-none-elf-g++ -specs=$DEVKITPRO/libnx/switch.specs -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE @objects.txt -o tlou-nx.elf \
  -Wl,--wrap=__libnx_exception_entry -Wl,--wrap=_sbrk_r -Wl,-Map,tlou-nx.map -L$DEVKITPRO/portlibs/switch/lib -L$DEVKITPRO/libnx/lib -lavcodec -lswresample -lavutil -ldav1d -lz -ldeko3d -lnx -lm
if aarch64-none-elf-objdump -d tlou-nx.elf | grep -E "\b(tpidr_el0|cntvct_el0)\b" | head -5 | grep .; then
  echo "the Switch closes these registers to programs"
  exit 1
fi
nacptool --create "The Last of Us Remastered" "LoLrD" "0.0.1" tlou-nx.nacp
elf2nro tlou-nx.elf tlou-nx.nro --icon=icon.jpg --nacp=tlou-nx.nacp --romfsdir=inside
'
ls -la tlou-nx.nro
