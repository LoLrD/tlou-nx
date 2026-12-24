#!/usr/bin/env python3
import argparse
import os
import re
import struct
import sys
import zlib
from collections import defaultdict
from dataclasses import dataclass
from functools import cache
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "tools" / "shaders")]

from psarc import Archive, unpack
from states import Program, State, save

PIXEL, VERTEX, COMPUTE = 0, 1, 6
RUNTIME, VERTEX_AT, PIXEL_AT, COMPUTE_AT = 456, 40, 200, 432
FOOTER, FOOTER_SIZE, HEADED = b"OrbShdr", 28, 0xBEEB03FF
OWN_ARCHIVE, OWN_KINDS = "patch.psarc", (".cxo", ".pxo", ".vxo", ".pak")
LEVELS = "build/ps4/main/world-*[a-z].psarc.lz4b"
SCREEN = ((480.0, 240.0), (270.0, 135.0), (4 / 1920, 4 / 960), (4 / 1080, 4 / 540))


@dataclass
class Listed:
    hash: int
    stage: int
    logical: int
    words: int
    user: bytes
    flat: bytes
    runtime: bytes
    fetched: bool


@cache
def archive_of(game: Path, name: str) -> Archive:
    return Archive(game / f"{name}.lz4b")


def float_word(value: float) -> int:
    return struct.unpack("<I", struct.pack("<f", value))[0]


SCREEN_WORDS = {float_word(full): float_word(small) for full, small in SCREEN}


def listed(path: Path) -> list[Listed]:
    raw = path.read_bytes()
    if raw[:4] != b"GSHL":
        raise ValueError(f"{path} is not a shader list")
    data = zlib.decompress(raw[24:])
    count, at = struct.unpack_from("<I", data)[0], 4
    result = []
    for _ in range(count):
        size = struct.unpack_from("<I", data, at)[0]
        record, at = data[at + 4:at + 4 + size], at + 4 + size
        _, shader, stage, logical, _, words = struct.unpack_from("<IQIIQI", record)
        flat_end = 100 + 4 * struct.unpack_from("<I", record, 96)[0]
        runtime_size = struct.unpack_from("<I", record, flat_end)[0]
        runtime_end = flat_end + 4 + runtime_size
        geometry_end = runtime_end + 4 + 4 * struct.unpack_from("<I", record, runtime_end)[0]
        result.append(Listed(shader, stage, logical, words, record[32:96], record[100:flat_end], record[flat_end + 4:runtime_end], bool(record[geometry_end + 12])))
    return result


def placed(path: Path) -> dict[int, Program]:
    result = {}
    for line in path.read_text().splitlines():
        if line.startswith("#"):
            continue
        shader, name, entry, at, size, footer, *edits = line.split()
        program = Program(int(shader, 16), name.removeprefix("/app0/"), int(entry), int(at), int(size), int(footer) + FOOTER_SIZE - int(at))
        program.edits = [(int(word, 16), 0, int(change, 16)) for edit in edits for word, change in [pair.split(":") for pair in edit[2:].split(",")]]
        result[program.hash] = program
    return result


def headed(archive: Archive, wanted: set[int]) -> dict[int, Program]:
    result = {}
    for number, entry in enumerate(archive.entries):
        if not entry.name.endswith(OWN_KINDS) or entry.size > 64 << 20:
            continue
        data = archive.read(entry)
        end = data.find(FOOTER)
        while end >= 0:
            shader = struct.unpack_from("<Q", data, end + 16)[0]
            size = struct.unpack_from("<I", data, end + 8)[0] >> 8
            if shader in wanted and shader not in result:
                starts = (at for at in range(end - size, max(end - size - 1024, 0), -4) if struct.unpack_from("<I", data, at)[0] == HEADED and (struct.unpack_from("<I", data, at + 4)[0] + 1) * 8 == end - at)
                start = next(starts, None)
                if start is not None:
                    result[shader] = Program(shader, OWN_ARCHIVE, number, start, size, end + FOOTER_SIZE - start)
            end = data.find(FOOTER, end + 1)
    return result


def signatures(path: Path) -> set[int]:
    result = set()
    archive = Archive(path)
    for entry in archive.entries:
        if not entry.name.endswith(OWN_KINDS):
            continue
        rest = b""
        for packed, plain in archive.blocks(entry):
            data = rest + unpack(packed, plain)
            result |= {struct.unpack_from("<Q", data, at.start() + 16)[0] for at in re.finditer(FOOTER, data[:len(data) - FOOTER_SIZE + len(FOOTER)])}
            rest = data[1 - FOOTER_SIZE:]
    return result


def edited(program: Program, code: bytes) -> list[int]:
    words = list(struct.unpack_from(f"<{program.size // 4}I", code))
    changes = {word: change for word, _, change in program.edits}
    new = [value ^ changes.get(k, 0) for k, value in enumerate(words)]
    new = [SCREEN_WORDS.get(value, value) for value in new]
    program.edits = [(k, old, value) for k, (old, value) in enumerate(zip(words, new)) if old != value]
    return new


def discards(words: list[int]) -> bool:
    return any(word >> 26 == 0x3E and word & 0x180F == 0x1800 and after == 0 for word, after in zip(words, words[1:]))


def early_depths(shader: Listed, words: list[int]) -> list[bool]:
    if shader.stage != PIXEL or discards(words):
        return [False]
    return [True, False] if words[0] == HEADED else [True]


def runtime_of(shader: Listed, early_depth: bool) -> bytes:
    logical, stage, *numbers = struct.unpack_from("<9I", shader.runtime)
    denorm, denorm_wide, rounding, rounding_wide, users, inputs, registers = numbers
    result = bytearray(RUNTIME)
    struct.pack_into("<II4B3IB", result, 0, stage, logical, denorm, denorm_wide, rounding, rounding_wide, registers, users, inputs, 1)
    if shader.stage == VERTEX:
        _, _, vertex_offset, instance_offset, expanded = struct.unpack_from("<IIHHB", shader.runtime, 36)
        outputs, *slots = struct.unpack_from("<I12B", shader.runtime, 64)
        unclipped, planes = struct.unpack_from("<xBxxI", shader.runtime, 80)
        struct.pack_into("<IIHHBB2x28xI12BxB2xI", result, VERTEX_AT, 1, 1, vertex_offset, instance_offset, 0, expanded, outputs, *slots, unclipped, planes)
    if shader.stage == PIXEL:
        result[PIXEL_AT:PIXEL_AT + 140] = shader.runtime[64:204]
        for k in range(8):
            formats, swizzle = struct.unpack_from("<I4s", shader.runtime, 204 + 8 * k)
            struct.pack_into("<5B4s", result, PIXEL_AT + 140 + 9 * k, formats & 63, formats >> 6 & 15, formats >> 10 & 7, formats >> 13 & 15, formats >> 17 & 1, swizzle)
        depth, samples, mask, front, dual, clip = struct.unpack_from("<I5B", shader.runtime, 268)
        struct.pack_into("<3I4B", result, PIXEL_AT + 212, depth, samples, mask, front, dual, clip, early_depth)
    if shader.stage == COMPUTE:
        result[COMPUTE_AT:COMPUTE_AT + 19] = shader.runtime[64:83]
    return bytes(result)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("list", type=Path)
    parser.add_argument("places", type=Path)
    parser.add_argument("game", type=Path, nargs="?", default=os.environ.get("PACKED"))
    args = parser.parse_args()
    groups = defaultdict(list)
    for shader in listed(args.list):
        if not shader.fetched:
            groups[shader.hash].append(shader)
    places = placed(args.places)
    places |= headed(archive_of(args.game, OWN_ARCHIVE), groups.keys() - places.keys())
    programs = [places[shader] for shader in sorted(groups) if shader in places]
    levels = {f"build/ps4/main/{path.stem}": signatures(path) for path in sorted(args.game.glob(LEVELS)) if "-textures" not in path.name}
    for program in programs:
        program.levels = [name for name, shaders in levels.items() if program.hash in shaders]
        archive = archive_of(args.game, program.archive)
        words = edited(program, archive.part(archive.entries[program.entry], program.at, program.size))
        program.states = [State(shader.stage, shader.user, shader.flat, runtime_of(shader, early)) for shader in groups[program.hash] for early in early_depths(shader, words)]
    path = ROOT / "games" / "tlou" / "shaders" / "states.xz"
    save(path, programs)
    print(f"{sum(len(program.states) for program in programs)} states of {len(programs)} shaders, {len(groups) - len(programs)} shaders not found, {path.stat().st_size >> 10} KB")
    return 0


if __name__ == "__main__":
    sys.exit(main())
