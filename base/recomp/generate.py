import argparse
import json
import re
import sys
import time
from collections import defaultdict
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import calls
import flow
import image as images
import kept
from emit import Emitter
from registers import RESULTS
from world import REGION, World

BUCKET = 15
WORLD: World | None = None
SHARED = re.compile(r"__atomic_|guest_(?:pause|idle)\(|GUEST_[SL]FENCE\(")
PLAIN = re.compile(r"\b(LW?|S)(8|16|32|64)\(")
STORE = re.compile(r"\b(S)(8|16|32|64)\(")
CALL = re.compile(r"(?<!&)\b(f_[0-9a-f]{7})\(")
HAND = re.compile(r"\bf_([0-9a-f]{7})\b")
REFERENCE = re.compile(r"\b(f_[0-9a-f]{7}(?:_original)?|imp_\w+|f_missing_\w+)\b")
FIXED = re.compile(r"\b(LA|SO)(16|32|64)(\(\(u64\)\(G_[0-9a-f]+ \+ (0x[0-9a-f]+)\))")
LOAD = re.compile(r"\bL(8|16|32|64)\(")
STEADY = re.compile(r"\bL(8|16|32|64)(\(\(u64\)\(G_([0-9a-f]+) \+ (0x[0-9a-f]+)\)\))")
OWN = re.compile(r"\b(\w+) = c->fs;\n\1 = \1 \+ LS64[^\n]*\n\w+ = L(?=64\(\1\);\n)")
AROUND = ("regions.h", "image.S", "tables.c", "stubs.c", "image.bin", "image_start.h", "report.json")
NOT_KEPT = 3
INSIDE = r"(?:(?!GUEST_|L_|.*(?:goto|__atomic_|guest_)).*\n)*?"
HEAD = '#include "guest.h"\n#include "regions.h"\n\n'


def write(path: Path, text: str) -> bool:
    if path.exists() and path.read_text() == text:
        return False
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text)
    return True


def prepare(executable: Path, names: Path, replaced: frozenset[int], idle: frozenset[int], patches: Path | None, ordered: list[tuple[int, int]], plain: frozenset[int],
            marks: frozenset[int], loose: list[int] | None = None, usage: calls.Usage | None = None) -> None:
    global WORLD
    WORLD = World(images.load(executable, patches), names, loose)
    WORLD.replaced = replaced
    WORLD.idle = idle
    WORLD.ordered = ordered
    WORLD.plain = plain
    WORLD.mark = mark_of(marks)
    if usage:
        WORLD.needs, WORLD.uses, WORLD.answers, WORLD.given, WORLD.small = usage


def mark_of(offsets: frozenset[int]) -> re.Pattern:
    places = "|".join(f"0x{offset:x}ull" for offset in sorted(offsets)) or "(?!)"
    return re.compile(rf"GUEST_LFENCE\(\);\n{INSIDE}S8\(\w+ \+ (?:{places}), 0x1u\);\n{INSIDE}GUEST_SFENCE\(\);")


def steady(found: re.Match) -> str:
    return f"LS{found[1]}{found[2]}" if WORLD.image.read_only((int(found[3], 16) << REGION) + int(found[4], 16)) else found[0]


def fixed(found: re.Match) -> str:
    whole = int(found[4], 16) % (int(found[2]) // 8) == 0
    return f"{'LC' if found[1] == 'LA' else 'SC'}{found[2]}{found[3]}" if whole else found[0]


def in_order(found: re.Match) -> str:
    return f"{'SO' if found[1] == 'S' else 'LA'}{found[2]}("


def translate(start: int) -> str:
    world = WORLD
    world.setters = {}
    function = flow.discover(world.memory, start, start + world.functions[start], world.endless)
    text = OWN.sub(r"\g<0>S", STEADY.sub(steady, Emitter(function, world).run()))
    listed = any(low <= start < high for low, high in world.ordered)
    if listed or SHARED.search(text):
        marks_only = not listed and not SHARED.search(world.mark.sub("", text))
        text = (STORE if marks_only or start in world.plain else PLAIN).sub(in_order, text)
    return FIXED.sub(fixed, text)


def addresses(path: Path | None) -> frozenset[int]:
    lines = path.read_text().splitlines() if path else []
    return frozenset(int(line.split()[0], 16) for line in lines if line.strip())


def called_by_hand(folder: Path | None) -> frozenset[int]:
    texts = [file.read_text() for file in sorted(folder.glob("*.c"))] if folder else []
    return frozenset(int(name, 16) for text in texts for name in HAND.findall(text))


def ranges(path: Path | None) -> list[tuple[int, int]]:
    lines = path.read_text().splitlines() if path else []
    return [(int(low, 16), int(high, 16)) for low, high in (line.split()[:2] for line in lines if line.strip())]


def inline_copy(start: int) -> str:
    name = WORLD.definition(start)
    text = LOAD.sub(lambda found: f"LI{found[1]}(", translate(start)).replace("GUEST_NEAR(); ", "").replace("GUEST_NEAR();\n", "")
    return "static inline " + text.replace(f"{name}(", f"i_{name[2:]}(", 1)


def outlines(starts: list[int]) -> list[tuple[int, list[calls.Step], set[int]]]:
    return [(start, *calls.outline(WORLD, start)) for start in starts]


def use_of_registers(jobs: int, by_hand: frozenset[int], *about) -> calls.Usage:
    starts = sorted(WORLD.functions)
    parts = [starts[k:k + 512] for k in range(0, len(starts), 512)]
    image = WORLD.image
    open_ends = {value for _, value in image.relative if value in WORLD.functions} | {image.entry, image.tags[images.DT_INIT]} | by_hand
    bodies = {}
    with ProcessPoolExecutor(jobs, initializer=prepare, initargs=about) as pool:
        for part in pool.map(outlines, parts):
            for start, steps, pointed in part:
                bodies[start] = steps
                open_ends |= pointed
    return calls.usage(bodies, open_ends, WORLD.replaced)


def bucket(job: tuple[int, list[int], Path]) -> dict:
    number, starts, folder = job
    WORLD.unsupported = defaultdict(list)
    WORLD.missing = set()
    texts = [translate(start) for start in starts]
    body = "\n".join(texts)
    own = {WORLD.definition(start) for start in starts}
    called = {int(name[2:], 16) for name in set(CALL.findall(body)) - own}
    copies = {WORLD.name(start): inline_copy(start) for start in sorted(called & WORLD.small - WORLD.replaced)}
    body = "\n".join([*copies.values(), CALL.sub(lambda found: f"i_{found[1][2:]}(" if found[1] in copies else found[0], body)])
    needed = sorted(set(REFERENCE.findall(body)) - own)
    declared = "".join(f"GuestFn {name};\n" for name in (*sorted(own), *needed))
    changed = write(folder / f"code_{number:03x}.c", HEAD + declared + "\n" + body)
    return {"changed": changed, "unsupported": {k: v for k, v in WORLD.unsupported.items()}, "missing": sorted(WORLD.missing)}


def regions(world: World, folder: Path) -> None:
    count = (len(world.memory) >> REGION) + 1
    lines = ["#pragma once\n", '#include "guest.h"\n']
    lines += [f'extern u8 G_{k:02x}[] __attribute__((visibility("hidden")));' for k in range(count)]
    lines.append(f"\n#define GUEST_IMAGE_SIZE {len(world.memory):#x}\n")
    write(folder / "regions.h", "\n".join(lines))
    apple = [f".globl _G_{k:02x}\n.private_extern _G_{k:02x}\n.set _G_{k:02x}, _guest_image + {k << REGION:#x}" for k in range(count)]
    other = [f".globl G_{k:02x}\n.hidden G_{k:02x}\n.set G_{k:02x}, guest_image + {k << REGION:#x}" for k in range(count)]
    size = (len(world.memory) + 0x3FFF) & ~0x3FFF
    text = "#ifdef __APPLE__\n.zerofill __DATA,__guest,_guest_image,%#x,14\n.globl _guest_image\n%s\n#else\n" % (size, "\n".join(apple))
    text += ".bss\n.balign 0x4000\n.globl guest_image\nguest_image:\n.space %#x\n%s\n#endif\n" % (size, "\n".join(other))
    write(folder / "image.S", text)


def tables(world: World, folder: Path) -> None:
    image = world.image
    pointers = sorted((at, value) for at, value in image.relative if value in world.functions)
    plain = sorted((at, value) for at, value in image.relative if value not in world.functions)
    imports = sorted((at, world.imports[index], addend) for at, index, addend in image.imported)
    lines = ['#include "guest.h"', '#include "tables.h"', ""]
    lines += [f"GuestFn {name};" for name in sorted({world.name(value) for _, value in pointers} | {world.name(image.entry), world.name(image.tags[images.DT_INIT])})]
    lines += [f"extern char imp_{name}[];" for name in sorted({name for _, name, _ in imports})]
    lines.append(f"\nconst GuestCode guest_code[{len(pointers)}] = {{")
    lines += [f"{{{at:#x}, {world.name(value)}}}," for at, value in pointers]
    lines.append(f"}};\nconst GuestData guest_data[{len(plain)}] = {{")
    lines += [f"{{{at:#x}, {value:#x}}}," for at, value in plain]
    lines.append(f"}};\nconst GuestImport guest_imports[{len(imports)}] = {{")
    lines += [f"{{{at:#x}, imp_{name} + {addend}, \"{name}\"}}," for at, name, addend in imports]
    lines.append("};")
    lines.append(f"const u32 guest_code_count = {len(pointers)}, guest_data_count = {len(plain)}, guest_import_count = {len(imports)};")
    lines.append(f"GuestFn *const guest_entry = {world.name(image.entry)};")
    lines.append(f"GuestFn *const guest_init = {world.name(image.tags[images.DT_INIT])};")
    tls = image.segment(images.PT_TLS)
    lines.append(f"const u32 guest_tls_size = {tls.size:#x}, guest_tls_align = {max(tls.align, 16):#x};")
    write(folder / "tables.c", "\n".join(lines) + "\n")
    stubs = ['#include "guest.h"', "", "Ret guest_stub(const char *name, u64 a, u64 b, u64 c, u64 d);", ""]
    for name in sorted(set(world.imports.values())):
        stubs.append(f"__attribute__((weak, swiftcall)) Ret imp_{name}(u64 a, u64 b, u64 c, u64 d) {{ return guest_stub(\"{name}\", a, b, c, d); }}")
    write(folder / "stubs.c", "\n".join(stubs) + "\n")
    start = 0
    end = max(s.address + s.file_size for s in image.segments if s.kind in (images.PT_LOAD, images.PT_SCE_RELRO))
    data = world.memory[start:end]
    if not (folder / "image.bin").exists() or (folder / "image.bin").read_bytes() != data:
        (folder / "image.bin").write_bytes(data)
    write(folder / "image_start.h", f"#pragma once\n\n#define GUEST_IMAGE_START {start:#x}\n#define GUEST_IMAGE_BYTES {len(data):#x}\n")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("executable", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--names", type=Path, default=Path(__file__).resolve().parent.parent / "runtime" / "names.txt")
    parser.add_argument("--replaced", type=Path)
    parser.add_argument("--idle", type=Path)
    parser.add_argument("--patches", type=Path)
    parser.add_argument("--ordered", type=Path)
    parser.add_argument("--plain", type=Path)
    parser.add_argument("--marks", type=Path)
    parser.add_argument("--natives", type=Path)
    parser.add_argument("--jobs", type=int, default=6)
    parser.add_argument("--kept", type=Path)
    parser.add_argument("--only-kept", action="store_true")
    args = parser.parse_args()
    begin = time.time()
    by_hand = called_by_hand(args.natives)
    key = kept.key_of(args, by_hand)
    taken = kept.take(args.kept, key, args.output) if args.kept else None
    if taken is not None:
        print(f"translation {key} was made before: {taken} files changed, {time.time() - begin:.0f} s")
        return 0
    if args.only_kept:
        return NOT_KEPT
    replaced, idle, plain, marks = addresses(args.replaced), addresses(args.idle), addresses(args.plain), addresses(args.marks)
    ordered = ranges(args.ordered)
    prepare(args.executable, args.names, replaced, idle, args.patches, ordered, plain, marks)
    buckets = defaultdict(list)
    for start in sorted(WORLD.functions):
        buckets[start >> BUCKET].append(start)
    folder = args.output
    folder.mkdir(parents=True, exist_ok=True)
    regions(WORLD, folder)
    tables(WORLD, folder)
    jobs = [(number, starts, folder) for number, starts in sorted(buckets.items(), key=lambda item: -len(item[1]))]
    unsupported, missing, changed = defaultdict(list), set(), 0
    about = (args.executable, args.names, replaced, idle, args.patches, ordered, plain, marks, WORLD.loose)
    usage = use_of_registers(args.jobs, by_hand, *about)
    with ProcessPoolExecutor(args.jobs, initializer=prepare, initargs=(*about, usage)) as pool:
        for result in pool.map(bucket, jobs, chunksize=2):
            changed += result["changed"]
            missing.update(result["missing"])
            for kind, places in result["unsupported"].items():
                unsupported[kind] += places
    unread = {hex(start): " ".join(sorted(set(RESULTS) - answers)) for start, answers in sorted(usage.answers.items()) if len(answers) < len(RESULTS)}
    needs = {f"{start:07x}": " ".join(sorted(usage.needs[start])) for start in sorted((by_hand | replaced) & usage.needs.keys())}
    report = {"functions": len(WORLD.functions), "needs": needs, "loose": [hex(a) for a in WORLD.loose], "missing": [hex(a) for a in sorted(missing)], "unread": unread,
              "imports": sorted(WORLD.imports.values()),
              "unsupported": {k: [hex(a) for a in v] for k, v in sorted(unsupported.items(), key=lambda item: -len(item[1]))}}
    (folder / "report.json").write_text(json.dumps(report, indent=1) + "\n")
    if args.kept and kept.key_of(args, called_by_hand(args.natives)) == key:
        kept.keep(args.kept, key, folder, [*(f"code_{number:03x}.c" for number in sorted(buckets)), *AROUND])
    print(f"{len(WORLD.functions)} functions in {len(buckets)} files, {changed} changed, {time.time() - begin:.0f} s")
    print(f"unsupported: { {k: len(v) for k, v in report['unsupported'].items()} }; missing targets: {len(missing)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
