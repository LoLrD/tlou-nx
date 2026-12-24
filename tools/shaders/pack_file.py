import ctypes
import struct
import subprocess
from functools import cached_property
from pathlib import Path

HEAD, PROGRAM = struct.Struct("<4I2Q64s1024s"), struct.Struct("<3Q6I")
MARK = 0x33415053


class Library:
    def __init__(self, path: Path) -> None:
        self.data = path.read_bytes()
        mark, self.entry_size, count, size, self.variants, whole, _, _ = HEAD.unpack_from(self.data)
        if mark != MARK:
            raise ValueError(f"{path} is not a pack of shaders")
        if whole != len(self.data):
            raise ValueError(f"{path} has {len(self.data)} bytes of {whole}")
        self.programs = {fields[2]: fields for fields in PROGRAM.iter_unpack(self.data[HEAD.size:HEAD.size + count * PROGRAM.size])}
        self.dictionary = self.data[HEAD.size + count * PROGRAM.size:][:size]

    @cached_property
    def unpack(self):
        prefix = subprocess.run(["brew", "--prefix", "lz4"], capture_output=True, text=True, check=True).stdout.strip()
        return ctypes.CDLL(f"{prefix}/lib/liblz4.dylib").LZ4_decompress_safe_usingDict

    def plain(self, at: int) -> bytes:
        _, _, _, _, _, packed, size, _, _ = self.programs[at]
        out = ctypes.create_string_buffer(size)
        if self.unpack(self.data[at:at + packed], out, packed, size, self.dictionary, len(self.dictionary)) != size:
            raise ValueError(f"the program at {at:#x} is broken")
        return out.raw
