#!/usr/bin/env python3
import argparse
import os
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "tools" / "shaders")]

from psarc import Archive
from service_files import service_shaders
from shader_files import level_shaders
from states import load, save

STATES = ROOT / "games" / "tlou" / "shaders" / "states.xz"
LEVELS, SERVICES = ("build/ps4/main/world-*[a-z].psarc.lz4b", "build/ps4/main/*common.psarc.lz4b", "patch.psarc.lz4b"), "patch.psarc"


def main() -> int:
    parser = argparse.ArgumentParser(description="Adds to states.xz every shader of the game's archives the list does not have")
    parser.add_argument("game", type=Path, nargs="?", default=os.environ.get("PACKED"))
    args = parser.parse_args()
    paths = [path for pattern in LEVELS for path in sorted(args.game.glob(pattern)) if "-textures" not in path.name]
    archives = {str(path.relative_to(args.game)).removesuffix(".lz4b"): Archive(path) for path in paths}
    programs = [program for program in load(STATES) if not program.rare]
    codes = [archives[program.archive].part(archives[program.archive].entries[program.entry], program.at, program.size) for program in programs]
    known = {program.hash for program in programs}
    services = list(service_shaders(SERVICES, archives[SERVICES], known))
    levels = [program for program in level_shaders(archives, list(zip(programs, codes)), known) if program.states]
    save(STATES, programs + levels + services)
    for title, several in (("from the list", programs), ("more of the levels", levels), ("services", services)):
        print(f"{len(several)} {title} with {sum(len(program.states) for program in several)} states")
    print(f"{STATES.stat().st_size >> 10} KB")
    return 0


if __name__ == "__main__":
    sys.exit(main())
