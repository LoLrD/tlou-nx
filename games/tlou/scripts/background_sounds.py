#!/usr/bin/env python3
import argparse
import re
import struct
import sys
from collections.abc import Iterator
from hashlib import sha256
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools"))
from psarc import Archive

ARCHIVE = "build/ps4/main/core.psarc.lz4b"
BACKGROUND = re.compile(r"amb|loop|layer|wind|rain|river|water|room-?tone|bed")
NEVER_PLAYED = re.compile(r"test-|gs-track|surround-bed-test")
LONG, SAMPLES, RATE = 20, 1024, 48000
CHANNELS = (1, 2, 4)
CONFIG_AT = 44


def parts(wave: bytes) -> dict[bytes, bytes]:
    found, at = {}, 12
    while at + 8 <= len(wave):
        name, size = wave[at:at + 4], struct.unpack_from("<I", wave, at + 4)[0]
        found[name] = wave[at + 8:at + 8 + size]
        at += 8 + size
    return found


def is_background(path: str, pieces: int) -> bool:
    name = path.rsplit("/", 1)[-1].lower()
    if "/music/" in path or NEVER_PLAYED.match(name):
        return False
    return bool(BACKGROUND.search(name)) or pieces * SAMPLES >= LONG * RATE


def sounds(packed: Path) -> Iterator[tuple[bytes, int, bytes]]:
    archive, met = Archive(packed / ARCHIVE), set()
    for entry in archive.entries:
        if not entry.name.endswith(".xvag"):
            continue
        data = archive.read(entry)
        start = data.find(b"RIFF")
        if start < 0:
            continue
        wave = parts(data[start:])
        channels, size = struct.unpack_from("<H8xH", wave[b"fmt "], 2)
        pieces = len(wave[b"data"]) // size
        sound = wave[b"data"][:pieces * size]
        digest = sha256(sound).digest()
        if channels not in CHANNELS or digest in met or not is_background(entry.name, pieces):
            continue
        met.add(digest)
        yield wave[b"fmt "][CONFIG_AT:CONFIG_AT + 4], size, sound


def main() -> None:
    parser = argparse.ArgumentParser(description="Gives the sounds the game plays in the background, one after another, to tools/pack/ready_sounds.")
    parser.add_argument("--packed", type=Path, required=True)
    args = parser.parse_args()
    for config, size, sound in sounds(args.packed):
        sys.stdout.buffer.write(config + struct.pack("<II", size, len(sound) // size) + sound)


if __name__ == "__main__":
    main()
