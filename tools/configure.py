#!/usr/bin/env python3
import argparse
import os
import shutil
import sys
from pathlib import Path

from game import ROOT, Game, load

SYSROOT = ROOT.parent / "sysroot"
COMMON = ["-std=gnu11", "-ffp-contract=off", "-fno-strict-aliasing", "-fwrapv", "-fno-stack-protector", "-fno-math-errno",
          "-fno-asynchronous-unwind-tables", "-fno-unwind-tables", "-fno-common", "-Xclang", "-no-enable-noundef-analysis"]
QUIET = ["-Wno-everything"]
JOINED, FILE_BITS = "-ffp-contract=fast", 15
WITH_MEASURE, TO_MEASURE = int(os.environ.get("WITH_MEASURE") or 0), {"measure.c", "keys_table.c", "stance.c", "stopwatch.c"}
SDK = max((Path.home() / "VulkanSDK").glob("*/macOS"), default=Path())
LIBRARY = ROOT / "base" / "third_party" / "gcn-recompiler"
FRAMES = ROOT / "base" / "third_party" / "lsfg-deko3d"
TRANSLATOR = [f"-I{path}" for path in (ROOT / "base" / "recomp", ROOT / "base" / "platform", LIBRARY / "include", LIBRARY / "src", LIBRARY / "externals" / "fmt" / "include",
                                       LIBRARY / "externals" / "magic_enum" / "include", LIBRARY / "externals" / "boost", LIBRARY, LIBRARY / "externals" / "sirit" / "include", LIBRARY / "externals" / "sirit" / "src",
                                       LIBRARY / "externals" / "sirit" / "externals" / "SPIRV-Headers" / "include", LIBRARY / "externals" / "sirit" / "externals" / "SPIRV-Headers" / "include" / "spirv" / "unified1",
                                       ROOT / "out" / "shader", ROOT / "base" / "platform" / "switch", FRAMES / "include")] + ["-w", "-DFMT_USE_NONTYPE_TEMPLATE_ARGS=0"]
SAMPLED = "-fdebug-info-for-profiling"
PROFILE = ROOT / "tools" / "switch" / "commands.prof"
PROFILED = [ROOT / "base" / "gpu" / "dk", ROOT / "base" / "gpu" / "pm4", LIBRARY / "src" / "api" / "gcn_recompiler.cpp", LIBRARY / "src" / "shader_recompiler" / "ir" / "passes" / "flatten_extended_userdata_pass.cpp"]
RUNTIME = [ROOT / "base" / "runtime", ROOT / "base" / "third_party" / "atrac9_fast", ROOT / "base" / "third_party" / "minimp3"]
APART = ("fiber.c", "count.c")
WAYS = ("plain", "even", "counts", "commands", "guided")
COUNTS = ["-fprofile-instr-generate", "-mllvm -do-counter-promotion=true", "-Wno-error"]
LLVM = Path(os.environ.get("LLVM", "/opt/homebrew/opt/llvm/bin"))
LINKER = Path(os.environ.get("LLD", "/opt/homebrew/opt/lld/bin"))
COMMANDS = PROFILED[:2]
LTO_JOBS = os.environ.get("LTO_JOBS", "3")
GUIDED = ["-mllvm -hot-callsite-threshold=225", "-mllvm -inline-cold-callsite-threshold=225", "-mllvm -pgso=false", "-Wno-profile-instr-unprofiled", "-Wno-profile-instr-out-of-date"]
NEAR = ["-hot-callsite-threshold=225", "-inline-cold-callsite-threshold=225", "-pgso=false", "-vectorize-loops=false", "-vectorize-slp=false", "-unroll-runtime=false", "-unroll-allow-partial=false", "-unroll-full-max-count=0",
        "-unroll-allow-peeling=false", "-import-hot-multiplier=2", "-inline-threshold=100", "-split-machine-functions"]
STRICT = ["-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter"]
SWITCH = ["-target", "aarch64-none-elf", "-mcpu=cortex-a57+crc+crypto", "-mno-outline-atomics", "-O2", "-fPIE", "-fdirect-access-external-data", "-ffunction-sections", "-fdata-sections", "-D__SWITCH__=1", "-DHOST_SWITCH=1", "-D_GNU_SOURCE", "-nostdlibinc"]
SYSTEM = [f"-isystem {SYSROOT / path}" for path in ("devkitA64/aarch64-none-elf/include", "libnx/include")]
STANDARD = [f"-isystem {SYSROOT / 'devkitA64/aarch64-none-elf/include/c++/15.2.0' / path}" for path in ("", "aarch64-none-elf", "backward")]
TARGETS = {
    "mac": {"flags": ["-target", "arm64-apple-macos15", "-O2", "-DHOST_MAC=1"], "platform": "mac"},
    "switch": {"flags": [*SWITCH, *SYSTEM], "platform": "switch"},
}


def escape(path: Path | str) -> str:
    return str(path).replace("$", "$$").replace(" ", "$ ").replace(":", "$:")


def moved(text: str, folder: Path) -> str:
    return text.replace(f"{folder}/", "").replace(f"{ROOT}/", "../../").replace(f"{ROOT.parent}/", "../../../")


def sources(target: str, game: Game, renderer: str) -> tuple[list[Path], list[Path], list[Path]]:
    own = []
    for folder in (ROOT / "base" / "runtime", ROOT / "base" / "menu", ROOT / "base" / "platform" / TARGETS[target]["platform"], ROOT / "base" / "gpu" / "pm4", ROOT / "base" / "gpu" / renderer, game.folder / "natives"):
        own += sorted(p for p in folder.glob("*") if p.suffix in (".c", ".S", ".mm", ".cpp") and (WITH_MEASURE or p.name not in TO_MEASURE))
    generated = sorted((ROOT / "generated").glob("*.c")) + [ROOT / "generated" / "image.S"]
    return own, generated, sorted((ROOT / "base" / "third_party").glob("*/*.c"))


def joined_sources(game: Game) -> frozenset[str]:
    ranges = [[int(word, 16) for word in line.split()[:2]] for line in (game.folder / "config" / "joined.txt").read_text().splitlines()]
    return frozenset(f"code_{number:03x}.c" for start, end in ranges for number in range(start >> FILE_BITS, (end - 1 >> FILE_BITS) + 1))


def translator_sources() -> list[Path]:
    sirit = LIBRARY / "externals" / "sirit" / "src"
    found = [*sorted((LIBRARY / "src" / "shader_recompiler").rglob("*.cpp")), *sorted(sirit.glob("*.cpp")), *sorted((sirit / "instructions").glob("*.cpp"))]
    found.append(LIBRARY / "externals" / "fmt" / "src" / "format.cc")
    return found + [LIBRARY / "src" / path for path in ("video_core/amdgpu/pixel_format.cpp", "compat/shim.cpp", *(f"api/{name}.cpp" for name in ("gcn_recompiler", "gcn_msl", "gcn_spirv_geometry", "gcn_shader_cache", "gcn_rectlist")))]


def profile_flags(target: str, way: str, game: Game) -> list[str]:
    if way == "counts":
        return [*COUNTS, f"-fprofile-list={escape(game.folder / 'config' / 'count_skip.txt')}", *(["-mllvm -profile-correlate=binary"] if target == "switch" else [])]
    return ["-fprofile-instr-use=game.profdata", *GUIDED, *(["-fsplit-machine-functions"] if target == "switch" else [])]


def linking(whole: bool) -> str:
    return f"{LLVM}/clang++ -fuse-ld=lld --ld-path={LINKER}/ld64.lld -flto=thin -Wl,--thinlto-jobs={LTO_JOBS} {' '.join(f'-Wl,-mllvm,{key}' for key in NEAR if key != '-split-machine-functions')}" if whole else "clang++"


def near_rules() -> list[str]:
    return ["rule near", f"  command = {LINKER}/ld.lld -r -m aarch64elf --lto-O2 --thinlto-jobs={LTO_JOBS} --thinlto-cache-dir=near $keys @$out.rsp -o $out", "  rspfile = $out.rsp", "  rspfile_content = $in", "  description = join $out", ""]


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("target", choices=TARGETS)
    parser.add_argument("--ordered", action="store_true")
    parser.add_argument("--no-werror", action="store_true")
    parser.add_argument("--renderer", choices=("metal", "dk", "none"))
    parser.add_argument("--way", choices=WAYS, default="plain")
    parser.add_argument("--lto", choices=("none", "commands", "all"), default="none")
    parser.add_argument("--folder", type=Path)
    args = parser.parse_args()
    lto = args.lto if args.lto != "none" else ""
    args.renderer = args.renderer or ("metal" if args.target == "mac" else "dk")
    strict = [flag for flag in STRICT if not args.no_werror or flag != "-Werror"]
    game = load()
    folder = ROOT / (args.folder or Path("out") / args.target)
    folder.mkdir(parents=True, exist_ok=True)
    own, generated, borrowed = sources(args.target, game, args.renderer)
    own = [source for source in own if args.way == "counts" or source.name != "count.c"]
    flags = [*TARGETS[args.target]["flags"], *COMMON, f"-DGUEST_ORDERED={int(args.ordered)}", *(["-DWITH_COUNTS=1"] if args.way == "counts" else []),
             *(f"-I{ROOT / path}" for path in ("base/recomp", "base/runtime", "base/platform", "base/third_party", "generated"))]
    cache = "ccache " if shutil.which("ccache") else ""
    text = game.folder / "config" / "game.proftext"
    guides = args.way in ("commands", "guided") and text.exists()
    if args.way in ("commands", "guided") and not guides:
        print(f"no {text.relative_to(ROOT)}: built without a profile", file=sys.stderr)
    usual, counts = args.way == "plain" and not lto, folder / "game.profdata" if guides else game.folder / "config" / "count_skip.txt"
    llvm, guided = ("", "") if usual else ("${llvm}", " $guided")
    profiled = [*PROFILED, *([] if args.way == "commands" else [*RUNTIME, game.folder / "natives"])]
    lines = ["ninja_required_version = 1.10", f"flags = {' '.join(flags)}", *([] if usual else ["llvm ="]), "",
             "rule quiet", f"  command = {cache}{llvm}clang $flags $joined {' '.join(QUIET)}{guided} -MMD -MF $out.d -c $in -o $out", "  depfile = $out.d",
             "  deps = gcc", "  description = $in",
             "rule strict", f"  command = {cache}{llvm}clang $flags -DWITH_MEASURE={WITH_MEASURE} {' '.join(strict)}{' -Wno-format ' + SAMPLED + ' -isystem ' + str(SYSROOT / 'portlibs/switch/include') if args.target == 'switch' else ''} $guided -DGAME_NAME='\"{game.app}\"' -g -MMD -MF $out.d -c $in -o $out", "  depfile = $out.d",
             "  deps = gcc", "  description = $in",
             "rule metal", f"  command = {cache}clang++ -std=c++23 -target arm64-apple-macos15 -O2 -g -fobjc-arc -fno-strict-aliasing -DHOST_MAC=1 -DWITH_MEASURE={WITH_MEASURE} {' '.join(TRANSLATOR)} -MMD -MF $out.d -c $in -o $out",
             "  depfile = $out.d", "  deps = gcc", "  description = $in",
             "rule cpp", f"  command = {cache}{llvm}clang++ -std=c++23 {' '.join([*SWITCH, '-nostdinc++', *STANDARD, *SYSTEM])} -fno-strict-aliasing -fvisibility=hidden -DNDEBUG -DWITH_MEASURE={WITH_MEASURE} -g1 {SAMPLED} $guided {' '.join(TRANSLATOR)} -MMD -MF $out.d -c $in -o $out",
             "  depfile = $out.d", "  deps = gcc", "  description = $in",
             "rule link", f"  command = {linking(lto == 'all')} -target arm64-apple-macos15 -o $out @$out.rsp $libraries", "  rspfile = $out.rsp",
             "  rspfile_content = $in", "  description = link $out", "", *(near_rules() if lto else [])]
    if guides:
        lines += ["rule profile", f"  command = {LLVM}/llvm-profdata merge $in -o $out", "  description = $in", f"build {escape(counts)}: profile {escape(text)}", ""]
    objects, pieces, joined = [], {"game": [], "commands": []}, joined_sources(game)
    if args.target == "switch":
        borrowed += translator_sources() + sorted((FRAMES / "src").glob("*.cpp"))
    for rule, group in (("quiet", generated), ("quiet", borrowed), ("strict", own)):
        for source in group:
            target = folder / "obj" / source.relative_to(ROOT).with_suffix(source.suffix + ".o")
            is_game = group is generated and source.suffix == ".c"
            counted = args.way != "plain" and source.suffix in (".c", ".cpp", ".cc") and source.name not in APART and ((is_game and args.way != "commands") or any(path in (source, source.parent) for path in profiled))
            profiles = counted and (guides or args.way == "counts")
            guided = not profiles and args.target == "switch" and source.suffix != ".S" and any(path in (source, source.parent) for path in PROFILED)
            needed = PROFILE if guided else counts if profiles else None
            lines.append(f"build {escape(target)}: {'metal' if source.suffix == '.mm' else 'cpp' if source.suffix in ('.cpp', '.cc') else rule} {escape(source)}{f' | {escape(needed)}' if needed else ''}")
            piece = "game" if is_game and lto == "all" else "commands" if lto and args.target == "switch" and source.parent in COMMANDS and source.suffix != ".S" else None
            chosen = [*([f"-fprofile-sample-use={escape(PROFILE)}"] if guided else profile_flags(args.target, args.way, game) if profiles else []), *(["-flto=thin"] if piece else []), *(["-DGUEST_JOINED=1"] if piece == "game" else [])]
            if chosen:
                lines.append(f"  guided = {' '.join(chosen)}")
            if counted or piece:
                lines.append(f"  llvm = {LLVM}/")
            if source.parent == ROOT / "generated" and source.name in joined:
                lines.append(f"  joined = {JOINED}")
            (pieces[piece] if piece and args.target == "switch" else objects).append(target)
    for piece, parts in pieces.items():
        if parts:
            objects.append(folder / "obj" / f"{piece}.o")
            lines += [f"build {escape(objects[-1])}: near {' '.join(map(escape, parts))}", f"  keys = {' '.join(f'-mllvm {key}' for key in NEAR) if piece == 'game' else ''}"]
    (folder / "objects.txt").write_text("\n".join(str(o.relative_to(folder)) for o in objects) + "\n")
    lines.append(f"build code: phony {' '.join(escape(o) for o in [*pieces['game'], *objects][:len(generated)])}")
    if args.target == "mac":
        program = folder / game.name
        library, libraries = "", "-framework AudioToolbox -framework CoreFoundation -framework VideoToolbox -framework CoreMedia -framework CoreVideo"
        if args.renderer == "metal":
            library = f" | {escape(ROOT / 'out' / 'shader' / 'libgcn_recompiler.a')}"
            libraries += (f" {ROOT / 'out' / 'shader' / 'libgcn_recompiler.a'} -framework Metal -framework Foundation -framework CoreGraphics -framework ImageIO"
                          f" {' '.join(str(SDK / 'lib' / f'libspirv-cross-{part}.a') for part in ('msl', 'glsl', 'core'))}")
        lines += [f"build {escape(program)}: link {' '.join(map(escape, objects))}{library}", f"  libraries = {libraries}", f"default {escape(program)}"]
    (folder / "build.ninja").write_text(moved("\n".join(lines) + "\n", folder))
    print(f"{len(generated)} generated and {len(own)} own sources for {args.target}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
