import lzma
import struct
from dataclasses import dataclass, field
from pathlib import Path

HEAD, PLACE, STATE, EDIT = struct.Struct("<4sIII"), struct.Struct("<QQIIIIIII"), struct.Struct("<II64s"), struct.Struct("<III")
MARK = b"STAT"


@dataclass
class State:
    stage: int
    user: bytes
    flat: bytes
    runtime: bytes


@dataclass
class Program:
    hash: int
    archive: str
    entry: int
    at: int
    size: int
    tail: int
    edits: list[tuple[int, int, int]] = field(default_factory=list)
    levels: list[str] = field(default_factory=list)
    states: list[State] = field(default_factory=list)


def save(path: Path, programs: list[Program]) -> None:
    archives = sorted({name for program in programs for name in (program.archive, *program.levels)})
    names = "\n".join(archives).encode()
    runtime = len(programs[0].states[0].runtime)
    parts = [HEAD.pack(MARK, len(programs), runtime, len(names)), names]
    for program in programs:
        parts.append(PLACE.pack(program.hash, program.at, archives.index(program.archive), program.entry, program.size, program.tail, sum(1 << archives.index(name) for name in program.levels), len(program.edits), len(program.states)))
        parts += [EDIT.pack(*edit) for edit in program.edits]
        for state in program.states:
            parts += [STATE.pack(state.stage, len(state.flat), state.user), state.flat, state.runtime]
    path.parent.mkdir(exist_ok=True)
    path.write_bytes(lzma.compress(b"".join(parts), preset=9 | lzma.PRESET_EXTREME))


def load(path: Path) -> list[Program]:
    data = lzma.decompress(path.read_bytes())
    mark, count, runtime, names = HEAD.unpack_from(data)
    if mark != MARK:
        raise ValueError(f"{path} is not a list of shader states")
    at = HEAD.size + names
    archives = data[HEAD.size:at].decode().split("\n")
    programs = []
    for _ in range(count):
        shader, place, archive, entry, size, tail, levels, edits, states = PLACE.unpack_from(data, at)
        at += PLACE.size
        program = Program(shader, archives[archive], entry, place, size, tail, [EDIT.unpack_from(data, at + EDIT.size * k) for k in range(edits)], [name for k, name in enumerate(archives) if levels >> k & 1])
        at += EDIT.size * edits
        for _ in range(states):
            stage, flat, user = STATE.unpack_from(data, at)
            at += STATE.size
            program.states.append(State(stage, user, data[at:at + flat], data[at + flat:at + flat + runtime]))
            at += flat + runtime
        programs.append(program)
    return programs
