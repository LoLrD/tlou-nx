#!/usr/bin/env python3
import re
import subprocess
import sys
from pathlib import Path

MOVE = re.compile(r"\bmov\tx(\d+), #(-?\w+)")
MOVE_PART = re.compile(r"\bmovk\tx(\d+), #(\w+)(?:, lsl #(\d+))?")
PACKED = re.compile(rb"([0-9a-f]{32})-f\d")
MARK_LENGTH = 32


def mark_of_build(elf: Path) -> str:
    text = subprocess.run(["xcrun", "llvm-objdump", "-d", "--no-show-raw-insn", "--disassemble-symbols=gcn_shader_deserialize", str(elf)], check=True, capture_output=True, text=True).stdout
    registers, mark = {}, ""
    for line in text.splitlines():
        if found := MOVE.search(line):
            registers[found[1]] = int(found[2], 0) & (1 << 64) - 1
        elif (found := MOVE_PART.search(line)) and found[1] in registers:
            shift = int(found[3] or 0)
            registers[found[1]] = registers[found[1]] & ~(0xFFFF << shift) | int(found[2], 0) << shift
            part = registers[found[1]].to_bytes(8, "little")
            if shift == 48 and re.fullmatch(rb"[0-9a-f]{8}", part):
                mark += part.decode()
    return mark


def main() -> int:
    build = mark_of_build(Path(sys.argv[1]))
    packs = {mark.decode() for mark in PACKED.findall(Path(sys.argv[2]).read_bytes())}
    if len(build) != MARK_LENGTH:
        print("the mark of the shader translator was not found in the build")
        return 1
    if packs != {build}:
        print(f"the build and the shader pack come from different translators: {build} and {', '.join(sorted(packs)) or 'none'}. "
              "Run tools/shaders/pack.sh, tools/mac/build.sh switch and link.sh in one folder")
        return 1
    print("the build and the shader pack come from one translator")
    return 0


if __name__ == "__main__":
    sys.exit(main())
