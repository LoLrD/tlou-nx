#!/usr/bin/env python3
import argparse
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SYSROOT = ROOT.parent / "sysroot"
COMMON = ["-std=gnu11", "-ffp-contract=off", "-fno-strict-aliasing", "-fwrapv", "-fno-stack-protector", "-fno-math-errno",
          "-fno-asynchronous-unwind-tables", "-fno-unwind-tables", "-fno-common", "-Xclang", "-no-enable-noundef-analysis"]
QUIET = ["-Wno-everything"]
SDK = max((Path.home() / "VulkanSDK").glob("*/macOS"), default=Path())
LIBRARY = ROOT / "base" / "third_party" / "gcn-recompiler"
TRANSLATOR = [f"-I{path}" for path in (ROOT / "base" / "recomp", ROOT / "base" / "platform", LIBRARY / "include", LIBRARY / "src", LIBRARY / "externals" / "fmt" / "include",
                                       LIBRARY / "externals" / "magic_enum" / "include", LIBRARY / "externals" / "boost")] + ["-w", "-DFMT_USE_NONTYPE_TEMPLATE_ARGS=0"]
STRICT = ["-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter"]
TARGETS = {
    "mac": {"flags": ["-target", "arm64-apple-macos15", "-O2", "-DHOST_MAC=1"], "platform": "mac"},
    "switch": {"flags": ["-target", "aarch64-none-elf", "-mcpu=cortex-a57+crc+crypto", "-mno-outline-atomics", "-O2", "-fPIE",
                         "-ffunction-sections", "-D__SWITCH__=1", "-DHOST_SWITCH=1", "-D_GNU_SOURCE", "-nostdlibinc",
                         *(f"-isystem {SYSROOT / path}" for path in ("devkitA64/aarch64-none-elf/include", "libnx/include"))], "platform": "switch"},
}


def escape(path: Path | str) -> str:
    return str(path).replace("$", "$$").replace(" ", "$ ").replace(":", "$:")


def sources(target: str, game: Path, renderer: str) -> tuple[list[Path], list[Path], list[Path]]:
    own = []
    for folder in (ROOT / "base" / "runtime", ROOT / "base" / "platform" / TARGETS[target]["platform"], ROOT / "base" / "gpu" / "pm4", ROOT / "base" / "gpu" / renderer, game / "natives"):
        own += sorted(p for p in folder.glob("*") if p.suffix in (".c", ".S", ".mm"))
    generated = sorted((ROOT / "generated").glob("*.c")) + [ROOT / "generated" / "image.S"]
    return own, generated, sorted((ROOT / "base" / "third_party").glob("*/*.c"))


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("target", choices=TARGETS)
    parser.add_argument("--game", default="tlou")
    parser.add_argument("--ordered", action="store_true")
    parser.add_argument("--renderer", choices=("metal", "none"))
    args = parser.parse_args()
    args.renderer = args.renderer or ("metal" if args.target == "mac" else "none")
    game = ROOT / "games" / args.game
    folder = ROOT / "out" / args.target
    folder.mkdir(parents=True, exist_ok=True)
    own, generated, borrowed = sources(args.target, game, args.renderer)
    flags = [*TARGETS[args.target]["flags"], *COMMON, f"-DGUEST_ORDERED={int(args.ordered)}",
             *(f"-I{ROOT / path}" for path in ("base/recomp", "base/runtime", "base/platform", "base/third_party", "generated"))]
    cache = "ccache " if shutil.which("ccache") else ""
    lines = ["ninja_required_version = 1.10", f"flags = {' '.join(flags)}", "",
             "rule quiet", f"  command = {cache}clang $flags {' '.join(QUIET)} -MMD -MF $out.d -c $in -o $out", "  depfile = $out.d",
             "  deps = gcc", "  description = $in",
             "rule strict", f"  command = {cache}clang $flags {' '.join(STRICT)}{' -Wno-format' if args.target == 'switch' else ''} -g -MMD -MF $out.d -c $in -o $out", "  depfile = $out.d",
             "  deps = gcc", "  description = $in",
             "rule metal", f"  command = {cache}clang++ -std=c++23 -target arm64-apple-macos15 -O2 -g -fobjc-arc -fno-strict-aliasing -DHOST_MAC=1 {' '.join(TRANSLATOR)} -MMD -MF $out.d -c $in -o $out",
             "  depfile = $out.d", "  deps = gcc", "  description = $in",
             "rule link", "  command = clang++ -target arm64-apple-macos15 -o $out @$out.rsp $libraries", "  rspfile = $out.rsp",
             "  rspfile_content = $in", "  description = link $out", ""]
    objects = []
    for rule, group in (("quiet", generated), ("quiet", borrowed), ("strict", own)):
        for source in group:
            target = folder / "obj" / source.relative_to(ROOT).with_suffix(source.suffix + ".o")
            lines.append(f"build {escape(target)}: {'metal' if source.suffix == '.mm' else rule} {escape(source)}")
            objects.append(target)
    lines.append(f"build code: phony {' '.join(escape(o) for o in objects[:len(generated)])}")
    if args.target == "mac":
        program = folder / args.game
        libraries = "-framework AudioToolbox -framework CoreFoundation -framework VideoToolbox -framework CoreMedia -framework CoreVideo"
        if args.renderer == "metal":
            libraries += (f" {ROOT / 'out' / 'shader' / 'libgcn_recompiler.a'} -framework Metal -framework Foundation -framework CoreGraphics -framework ImageIO"
                          f" {' '.join(str(SDK / 'lib' / f'libspirv-cross-{part}.a') for part in ('msl', 'glsl', 'core'))}")
        lines += [f"build {escape(program)}: link {' '.join(map(escape, objects))}", f"  libraries = {libraries}", f"default {escape(program)}"]
    (folder / "build.ninja").write_text("\n".join(lines) + "\n")
    print(f"{len(generated)} generated and {len(own)} own sources for {args.target}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
