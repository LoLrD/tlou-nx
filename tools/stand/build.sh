#!/usr/bin/env bash
set -euo pipefail

source "$(dirname "${BASH_SOURCE[0]}")/../game.sh"
HERE="$ROOT/tools/stand" OUT="$ROOT/out/stand" BUILD="${1:-out/shaders}"
DEKO3D="${DEKO3D:-$ROOT/../ref/deko3d}"
SDK="$(ls -d "$HOME"/VulkanSDK/*/macOS | tail -1)"
mkdir -p "$OUT/deko" "$OUT/render" "$OUT/inc" "$OUT/code"
ln -sfn "$ROOT/../sysroot/libnx/include/switch" "$OUT/inc/switch"
cp "$HERE/inc/switch.h" "$OUT/inc/switch.h"
COMPILE="nice -n 10 clang++ -target arm64-apple-macos15 -O1 -g -w -Wno-invalid-constexpr -DNDEBUG -I$OUT/inc -I$OUT/dk/include"
if [ ! -f "$OUT/deko/ready" ] || [ "$HERE/prepare.py" -nt "$OUT/deko/ready" ]; then
  rm -rf "$OUT/dk"
  cp -R "$DEKO3D" "$OUT/dk"
  python3 "$HERE/prepare.py" "$OUT/dk/source"
  for f in "$OUT"/dk/source/*.cpp "$OUT"/dk/source/maxwell/*.cpp; do
    $COMPILE -std=gnu++17 -fno-rtti -fno-exceptions -D__DK_INTERNAL__ -I"$OUT/dk/source" -I"$OUT/dk/source/maxwell" -I"$OUT/dk/generated" -c "$f" -o "$OUT/deko/$(basename "$f" .cpp).o"
  done
  touch "$OUT/deko/ready"
fi
cd "$ROOT"
tools/mac/build.sh mac
python3 "$HERE/shaders.py" "$BUILD/glsl" "$BUILD/all.bin" "$OUT/code"
L=base/third_party/gcn-recompiler
RENDER="-DHOST_MAC=1 -DFMT_USE_NONTYPE_TEMPLATE_ARGS=0 -fno-strict-aliasing -Ibase/recomp -Ibase/platform -Ibase/platform/switch -Ibase/runtime -Ibase/third_party -Igenerated -I$L/include -I$L/src -I$L/externals/fmt/include -I$L/externals/magic_enum/include -I$L/externals/boost -I$L -I$L/externals/sirit/include -I$L/externals/sirit/src -I$L/externals/sirit/externals/SPIRV-Headers/include -I$L/externals/sirit/externals/SPIRV-Headers/include/spirv/unified1 -Iout/shader"
rm -f "$OUT"/render/* "$OUT/game"
for f in base/gpu/dk/*.cpp; do $COMPILE -std=c++23 $RENDER -c "$f" -o "$OUT/render/$(basename "$f").o"; done
for f in "$HERE"/*.cpp; do $COMPILE -std=c++23 $RENDER -c "$f" -o "$OUT/render/stand_$(basename "$f").o"; done
nice -n 10 clang -target arm64-apple-macos15 -O1 -g -w -I"$OUT/inc" -I"$OUT/dk/include" $RENDER -c base/gpu/dk/system.c -o "$OUT/render/system.c.o"
{ grep -v gpu/metal out/mac/objects.txt | sed 's#^#out/mac/#'; ls "$OUT"/render/*.o "$OUT"/deko/*.o; } > "$OUT/objects.txt"
SEEN="$(printf -- '-Wl,-U,___wrap_%s ' nvMapCreate nvAddressSpaceMap nvAddressSpaceMapFixed nvAddressSpaceUnmap nvGpuChannelAppendEntry)"
clang++ -target arm64-apple-macos15 $SEEN -o "$OUT/game" @"$OUT/objects.txt" out/shader/libgcn_recompiler.a "$SDK"/lib/libspirv-cross-{msl,glsl,core}.a \
  -framework AudioToolbox -framework CoreFoundation -framework VideoToolbox -framework CoreMedia -framework CoreVideo -framework CoreGraphics -framework ImageIO -framework Foundation 2> >(grep -v "ld: warning" >&2)
echo "the stand is built"
