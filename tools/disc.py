import struct
from dataclasses import dataclass
from pathlib import Path

ABOUT, SFO_HEAD, SFO_ENTRY, TEXT = "sce_sys/param.sfo", struct.Struct("<4s4I"), struct.Struct("<HHIII"), 0x204
ARCHIVE_HEAD, ARCHIVE_ENTRY = struct.Struct(">4sI4sIIIII"), struct.Struct(">16sI5s5s")


@dataclass(frozen=True)
class Disc:
    folder: Path
    number: str
    titles: dict[str, str]


def about_of(path: Path) -> dict[str, str | int]:
    data = path.read_bytes()
    mark, _, keys, values, count = SFO_HEAD.unpack_from(data)
    if mark != b"\0PSF":
        raise ValueError(f"{path} does not describe a game")
    found = {}
    for k in range(count):
        key, kind, size, _, value = SFO_ENTRY.unpack_from(data, SFO_HEAD.size + k * SFO_ENTRY.size)
        name = data[keys + key:data.index(b"\0", keys + key)].decode()
        raw = data[values + value:values + value + size]
        found[name] = raw.rstrip(b"\0").decode("utf-8") if kind == TEXT else int.from_bytes(raw, "little")
    return found


def disc_in(folder: Path) -> Disc:
    about = about_of(folder / ABOUT)
    return Disc(folder, about["TITLE_ID"], {name: text for name, text in about.items() if name.startswith("TITLE") and name != "TITLE_ID"})


def archive_size(path: Path) -> int:
    with path.open("rb") as file:
        head = file.read(ARCHIVE_HEAD.size)
        if len(head) < ARCHIVE_HEAD.size or not head.startswith(b"PSAR"):
            raise ValueError(f"{path} is not an archive")
        _, _, _, table, entry_size, count, block, _ = ARCHIVE_HEAD.unpack(head)
        body = file.read(table - ARCHIVE_HEAD.size)
    if len(body) < table - ARCHIVE_HEAD.size:
        return table
    width = max(1, ((block - 1).bit_length() + 7) // 8)
    places = body[count * entry_size:]
    sizes = [int.from_bytes(places[k:k + width], "big") or block for k in range(0, len(places) // width * width, width)]
    last = table
    for k in range(count):
        _, first, size, offset = ARCHIVE_ENTRY.unpack_from(body, k * entry_size)
        whole = int.from_bytes(size, "big")
        blocks = -(-whole // block)
        last = max(last, int.from_bytes(offset, "big") + sum(sizes[first:first + blocks]))
    return last
