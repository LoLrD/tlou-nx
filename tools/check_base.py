#!/usr/bin/env python3
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
NAMES = re.compile(r"\b(tlou|cusa\d{5}|naughty|ellie|joel|gow3|kratos)\b", re.I)
ADDRESSES = re.compile(r"\b(?:f_|sub_)(?:0x)?[0-9a-f]{5,}\b", re.I)
SOURCES = {".c", ".cpp", ".h", ".hpp", ".s", ".S", ".py", ".sh", ".cmake", ".txt"}


def main() -> int:
    found = []
    for path in sorted((ROOT / "base").rglob("*")):
        if path.suffix not in SOURCES or not path.is_file() or "third_party" in path.parts:
            continue
        for number, line in enumerate(path.read_text(errors="replace").splitlines(), 1):
            if NAMES.search(line) or ADDRESSES.search(line):
                found.append(f"{path.relative_to(ROOT)}:{number}: {line.strip()[:120]}")
    print("\n".join(found) if found else "base is free of game names and addresses")
    return bool(found)


if __name__ == "__main__":
    sys.exit(main())
