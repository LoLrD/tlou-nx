import re
import struct
import sys
from collections import defaultdict
from collections.abc import Iterable
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "tools" / "shaders")]

from psarc import Archive
from states import Program, State, Stream, place

PIXEL, VERTEX, COMPUTE = 0, 1, 6
STAGES = {0: PIXEL, 1: VERTEX, 4: COMPUTE}
RUNTIME, VERTEX_AT, PIXEL_AT, KINDS = 456, 40, 200, {PIXEL: 0, VERTEX: 3, COMPUTE: 5}
FOOTER, FOOTER_SIZE, MOST_BETWEEN, HEADER_ROOM = b"OrbShdr", 28, 512, 400
SCREEN = ((480.0, 240.0), (270.0, 135.0), (4 / 1920, 4 / 960), (4 / 1080, 4 / 540))
WIDE_ENCODINGS = {0x34, 0x36, 0x37, 0x38, 0x3A, 0x3C, 0x3E}
IMAGE, LOAD_MIP, AUTO_LEVEL = 0x3C, 1, {0x20, 0x21, 0x25, 0x26, 0x28, 0x29, 0x2D, 0x2E}
RSRC1, RSRC2, DEPTH_OUT, COLOR_OUT, INPUT_ENABLE, INPUT_ADDRESS, INPUTS, BARYCENTRIC, DEPTH_CONTROL, LABELS, LABEL_LIST = 6, 7, 8, 9, 10, 11, 12, 13, 14, 16, 18
DISCARD, FRONT_FACE, FIRST_LABEL = 1 << 6, 1 << 24, 0x10
RGBA8, RG16F, RGBA16F = (10, 0, (4, 5, 6, 7)), (5, 7, (4, 5, 0, 0)), (12, 7, (4, 5, 6, 7))
TWO_TARGETS, SHADOW_BYTES = 0x44, 400
TWO_FLOATS, THREE_FLOATS, FOUR_FLOATS, LAID_OUT = 0x2005F22C, 0x2006F3AC, 0x20077FAC, {12, 16, 24, 36, 40, 52}
NEIGHBOURS, MOST_INPUTS = 8, 32


@dataclass
class Found:
    hash: int
    stage: int
    archive: str
    entry: int
    at: int
    code: bytes
    tail: int
    header: tuple[int, ...]


def float_word(value: float) -> int:
    return struct.unpack("<I", struct.pack("<f", value))[0]


SCREEN_WORDS = {float_word(full): float_word(small) for full, small in SCREEN}


def words_of(code: bytes) -> list[int]:
    return list(struct.unpack_from(f"<{len(code) // 4}I", code))


def length_of(word: int) -> int:
    literal = word & 0xFF == 0xFF
    if word >> 26 in WIDE_ENCODINGS:
        return 2
    if word >> 27 == 0x18:
        return 1 + (literal and not word >> 8 & 1)
    if not word >> 31:
        return 1 + (word & 0x1FF == 0xFF or word >> 25 in (0x20, 0x21))
    if word >> 30 != 2 or word >> 23 == 0x17F:
        return 1
    if word >> 23 == 0x17D:
        return 1 + literal
    if word >> 28 == 0xB:
        return 1 + (word >> 23 & 31 == 21)
    return 1 + (literal or word >> 8 & 0xFF == 0xFF)


def instructions(words: list[int]) -> Iterable[tuple[int, int]]:
    at = 0
    while at < len(words):
        size = length_of(words[at])
        if at + size <= len(words):
            yield at, size
        at += size


def loaded(code: bytes, pixel: bool) -> list[tuple[int, int, int]]:
    words, edits = words_of(code), []
    for at, size in instructions(words):
        word = new = words[at]
        if pixel and word >> 26 == IMAGE:
            operation = word >> 18 & 0x7F
            new = word ^ (1 if operation in AUTO_LEVEL else 1 << 18 if operation == LOAD_MIP else 0)
        elif pixel and word >> 25 == 0x3F and word >> 9 & 0xFF == 0x3A:
            new = word & 0xFFFE0000 | 0x280
        if new != word:
            edits.append((at, word, new))
        if size == 2 and word >> 26 not in WIDE_ENCODINGS and words[at + 1] in SCREEN_WORDS:
            edits.append((at + 1, words[at + 1], SCREEN_WORDS[words[at + 1]]))
    return edits


def header_before(data: bytes, footer: int, size: int) -> tuple[int, tuple[int, ...]] | None:
    for between in range(0, MOST_BETWEEN, 4):
        start = footer - between - size
        if start < 0:
            return None
        whole, first = footer + FOOTER_SIZE - start, max(0, start - HEADER_ROOM)
        at = data.rfind(struct.pack("<II", whole, 0), first, start)
        while at >= 0:
            if struct.unpack_from("<I", data, at + 8)[0] & 0x7FFFFF == whole:
                return start, struct.unpack_from(f"<{(start - at) // 4}I", data, at) + (0,) * LABEL_LIST
            at = data.rfind(struct.pack("<II", whole, 0), first, at)
    return None


def shaders_in(name: str, archive: Archive, known: set[int]) -> Iterable[Found]:
    for number, entry in enumerate(archive.entries):
        if not entry.name.endswith(".pak"):
            continue
        data = archive.read(entry)
        for footer in re.finditer(FOOTER, data[:len(data) - FOOTER_SIZE + len(FOOTER)]):
            about, shader = struct.unpack_from("<I", data, footer.start() + 8)[0], struct.unpack_from("<Q", data, footer.start() + 16)[0]
            stage = STAGES.get(about >> 2 & 15)
            if shader in known or stage not in (PIXEL, VERTEX):
                continue
            found = header_before(data, footer.start(), about >> 8)
            if found:
                known.add(shader)
                start, header = found
                yield Found(shader, stage, name, number, start, data[start:start + (about >> 8)], footer.end() - len(FOOTER) + FOOTER_SIZE - start, header)


def sampled(mask: int) -> int:
    return mask & ~2 | 1 if mask & 2 else mask


def targets_of(shader: Found) -> list[tuple]:
    header = shader.header
    if header[COLOR_OUT] & 0xFF == TWO_TARGETS:
        return [(RGBA8, RGBA8), (RGBA16F, RGBA16F), (None, RGBA8)]
    if header[DEPTH_CONTROL] & DISCARD and len(shader.code) < SHADOW_BYTES:
        return [(), (RG16F,), (RGBA16F,)]
    return [(RGBA16F,)]


def common_runtime(header: tuple[int, ...], stage: int, inputs: int) -> bytearray:
    mode, result = header[RSRC1] >> 12, bytearray(RUNTIME)
    struct.pack_into("<II4B3IB", result, 0, stage, KINDS[stage], mode >> 4 & 3, mode >> 6 & 3, mode & 3, mode >> 2 & 3, (header[RSRC1] & 63) * 4 + 4, header[RSRC2] >> 1 & 31, inputs, 1)
    return result


def labels_of(header: tuple[int, ...]) -> list[int]:
    return [(header[LABEL_LIST + k // 2] >> 16 * (k % 2) & 0xFFFF) - FIRST_LABEL & 31 for k in range(header[LABELS] & 0xFF)]


def pixel_runtime(header: tuple[int, ...], inputs: list[int], targets: tuple, early: bool) -> bytes:
    result = common_runtime(header, PIXEL, 0)
    struct.pack_into("<3I", result, PIXEL_AT, sampled(header[INPUT_ENABLE]), sampled(header[INPUT_ADDRESS]), header[INPUTS] & 63)
    for k, label in enumerate(inputs):
        struct.pack_into("<B", result, PIXEL_AT + 12 + 4 * k, label)
    for k, target in enumerate(targets):
        if target:
            data, number, swizzle = target
            struct.pack_into("<9B", result, PIXEL_AT + 140 + 9 * k, data, number, 0, header[COLOR_OUT] >> 4 * k & 15, 0, *swizzle)
    struct.pack_into("<3I4B", result, PIXEL_AT + 212, header[DEPTH_OUT], 1, bool(header[DEPTH_OUT]), bool(header[BARYCENTRIC] & FRONT_FACE), 0, 0, early)
    return bytes(result)


def vertex_runtime(header: tuple[int, ...], rectangles: bool = False) -> bytes:
    result = common_runtime(header, VERTEX, header[RSRC1] >> 24 & 3)
    struct.pack_into("<2I4x2B", result, VERTEX_AT, 1, 1, 0, rectangles)
    return bytes(result)


def table_words(code: bytes) -> list[int]:
    words, used = words_of(code), set()
    for at, _ in instructions(words):
        word = words[at]
        if word >> 27 == 0x18 and word >> 8 & 1 and not word >> 9 & 63 and word >> 22 & 31 < 5:
            first = word & 0xFF
            used |= set(range(first, first + (1 << (word >> 22 & 31))))
    return sorted(used)


def loads_of(code: bytes) -> list[tuple[int, int]]:
    words, tables, loads = words_of(code), {}, {}
    for at, _ in instructions(words):
        word = words[at]
        if word >> 27 == 0x18 and word >> 22 & 31 < 5:
            first, count, own = word >> 15 & 0x7F, 1 << (word >> 22 & 31), not word >> 9 & 63
            for k in range(0, count, 4):
                tables[first + k] = (word & 0xFF) + k if own else None
        elif word >> 26 == 0x38 and tables.get(words[at + 1] >> 14 & 0x7C) is not None:
            loads[tables[words[at + 1] >> 14 & 0x7C]] = (word >> 18 & 3) + 1
    return sorted(loads.items())


def fetched(code: bytes) -> tuple[int, ...]:
    return tuple(slot for slot, _ in loads_of(code))


def usual(code: bytes) -> tuple[Stream, ...]:
    streams, coordinates = [], True
    for slot, count in loads_of(code):
        coordinates &= count != 4
        stride, form = (16, FOUR_FLOATS) if count == 4 else (8, TWO_FLOATS) if count == 2 and coordinates else (12, THREE_FLOATS)
        streams.append(Stream(slot, stride << 16, form))
    return tuple(streams)


def streams_of(code: bytes, state: State) -> tuple[Stream, ...]:
    flat, places = words_of(state.flat), {offset: 16 + k for k, offset in enumerate(table_words(code))}
    return tuple(Stream(slot, flat[places[slot + 1]] & 0x3FFF0000, flat[places[slot + 3]]) for slot in fetched(code) if places[slot + 3] < len(flat))


def kind_of(stream: Stream) -> tuple:
    bent = stream.format in (THREE_FLOATS, FOUR_FLOATS) and stream.stride >> 16 in LAID_OUT
    return (stream.slot, stream.format) if bent else (stream.slot, stream.format, stream.stride)


def phrases(code: bytes) -> frozenset:
    words, names = words_of(code), []
    for at, _ in instructions(words):
        word = words[at]
        plain = not word >> 31
        names.append(word & (0xFE01FE00 if plain and word >> 25 in (0x3E, 0x3F) else 0xFE000000 if plain else 0xFFFC0000 if word >> 26 in WIDE_ENCODINGS else 0xFF800000))
    return frozenset(zip(names, names[1:], names[2:])) | frozenset(names)


class Vertices:
    def __init__(self, known: Iterable[tuple[bytes, list[State]]]) -> None:
        self.places, self.groups = {}, defaultdict(list)
        for code, states in known:
            own = phrases(code)
            mask = sum(1 << self.places.setdefault(phrase, len(self.places)) for phrase in own)
            self.groups[fetched(code)].append((mask, len(own), [streams_of(code, state) for state in states]))

    def near(self, code: bytes) -> list[tuple[Stream, ...]]:
        own = phrases(code)
        mask, size = sum(1 << self.places[phrase] for phrase in own if phrase in self.places), len(own)

        def likeness(one: tuple) -> float:
            common = (mask & one[0]).bit_count()
            return common / (size + one[1] - common)

        nearest = sorted(self.groups[fetched(code)], key=likeness, reverse=True)[:NEIGHBOURS]
        return list({tuple(map(kind_of, streams)): streams for several in ([usual(code)], *(several for _, _, several in reversed(nearest))) for streams in several}.values())


def states_of(shader: Found, vertices: Vertices) -> list[State]:
    if shader.stage == PIXEL:
        if shader.header[LABELS] & 0xFF != shader.header[INPUTS] & 63 or shader.header[INPUTS] & 63 > MOST_INPUTS:
            return []
        return [State(PIXEL, bytes(64), b"", pixel_runtime(shader.header, labels_of(shader.header), targets, not shader.header[DEPTH_CONTROL] & DISCARD)) for targets in targets_of(shader)]
    runtime = vertex_runtime(shader.header)
    return [State(VERTEX, bytes(64), b"", runtime, tuple(Stream(place(0, stream.slot), stream.stride, stream.format) for stream in streams)) for streams in vertices.near(shader.code)]


def program_of(shader: Found, vertices: Vertices) -> Program:
    edits, states = loaded(shader.code, shader.stage == PIXEL), states_of(shader, vertices)
    return Program(shader.hash, shader.archive, shader.entry, shader.at, len(shader.code), shader.tail, edits, [], states, rare=True)


def level_shaders(archives: dict[str, Archive], listed: list[tuple[Program, bytes]], known: set[int]) -> Iterable[Program]:
    vertices = Vertices((code, program.states) for program, code in listed if program.states[0].stage == VERTEX)
    seen = {code for _, code in listed}
    for name, archive in archives.items():
        for shader in shaders_in(name, archive, known):
            if shader.code not in seen:
                seen.add(shader.code)
                yield program_of(shader, vertices)
