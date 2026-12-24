import argparse
import bisect
import re
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from game import ROOT, load

APP = load().app


def names(elf: Path) -> list[tuple[int, str]]:
    output = subprocess.run(["nm", "-n", elf], capture_output=True, text=True, check=True).stdout
    parts = [line.split() for line in output.splitlines()]
    return [(int(part[0], 16), part[2]) for part in parts if len(part) == 3 and part[1] in "tTwW"]


def main() -> None:
    parser = argparse.ArgumentParser(description="Names the functions of a crash in a journal or a report of the console")
    parser.add_argument("journal", type=Path)
    parser.add_argument("elf", type=Path, help="the ELF of the build that was on the console")
    parser.add_argument("--threads", action="store_true")
    args = parser.parse_args()
    known = names(args.elf)
    starts = [address for address, _ in known]
    for line in args.journal.read_text(errors="replace").splitlines():
        found = re.search(rf"(?:{APP}|nro) ?\+ ?0x([0-9a-f]+)", line)
        if line.startswith("Thread Report") and not args.threads:
            break
        if not found:
            if re.search(r"^\s*(Result|Type|Threads\[|Break Reason|Address):?", line) or "STOP" in line or "CRASH" in line:
                print(line.rstrip()[:150])
            continue
        address = int(found[1], 16)
        at = bisect.bisect_right(starts, address) - 1
        print(f"  {line.strip().split()[0]:20} {known[at][1]}+{address - starts[at]:#x}")


if __name__ == "__main__":
    main()
