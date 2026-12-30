import argparse
import hashlib
import math
import os
import shutil
import struct
import subprocess
import sys
from pathlib import Path

TOOLS = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(TOOLS), str(TOOLS.parent / "base" / "recomp")]
from disc import ABOUT as DISC_ABOUT, archive_size, disc_in
from game import facts, load
from image import PT_LOAD, PT_SCE_DYNLIBDATA, PT_SCE_RELRO, read_elf

GB = 10 ** 9
IMAGE_GB, WORK_GB, CARD_GB, MEMORY_GB = 5, 10, 20, 7
FULL_MIPS_CARD_GB, COMPACT_WORK_GB = 26, 22
SELF_MARKS, ELF_MARK = (b"O\x15=\x1d", b"T\x14\xf5\xee"), b"\x7fELF"
EXECUTABLE = "eboot.bin"
TOLD = 5
GAME = load().folder
ABOUT = facts(GAME)
RIGHT = f'{ABOUT["TITLE"]} with update {ABOUT["UPDATE"]}'
SPEECH, ONLINE_SPEECH, SPEECH_END = Path(ABOUT["SPEECH"]), "-mp.psarc", "-sp.psarc"


def discs_in(folder: Path) -> list[Path]:
    places = [folder, *sorted(place for place in folder.iterdir() if place.is_dir())]
    return [place for place in places if (place / EXECUTABLE).is_file()]


def needed_files() -> dict[str, int]:
    lines = (GAME / "files.txt").read_text().splitlines()
    return {name: int(size) for size, name in (line.split(" ", 1) for line in lines)}


def kept_speech(disc: Path) -> list[Path]:
    kept = [name for name in os.environ.get("KEEP_SPEECH", "").split(",") if name]
    found = sorted((disc / SPEECH).glob(f"*{SPEECH_END}"))
    return [path for path in found if not kept or path.name.removesuffix(SPEECH_END) in kept]


def folder_problems(folder: Path, discs: list[Path]) -> list[str]:
    if len(discs) > 1:
        names = ", ".join(disc.name for disc in discs)
        return [f"{EXECUTABLE} is in several folders: {names}. If the game and its update are apart, copy the files of the update "
                "over the files of the game, and give that one folder"]
    if any(folder.glob("*.pkg")):
        return ["it holds .pkg packages. The build needs the files inside them, decrypted and unpacked on your own console"]
    return [f"there is no {EXECUTABLE} in it"]


def program_sum(path: Path) -> str:
    elf, segments, _ = read_elf(path)
    whole = hashlib.sha256()
    for segment in segments:
        if segment.kind in (PT_LOAD, PT_SCE_RELRO, PT_SCE_DYNLIBDATA):
            whole.update(elf[segment.offset:segment.offset + segment.file_size])
    return whole.hexdigest()


def executable_problems(path: Path) -> list[str]:
    with path.open("rb") as file:
        mark = file.read(4)
    if mark == ELF_MARK:
        return [f"{EXECUTABLE} was changed to a plain ELF file. Give it as the dump made it, in its SELF wrapper"]
    if mark not in SELF_MARKS:
        return [f"{EXECUTABLE} is not a program of the PS4, or it is damaged"]
    try:
        known = program_sum(path) in ABOUT["EXECUTABLE_SUMS"].split()
    except (ValueError, IndexError, struct.error):
        return [f"{EXECUTABLE} is still encrypted, or it is damaged. Dump the game again, decrypted, on your own console"]
    if known:
        return []
    return [f"{EXECUTABLE} is from another version of the game, or it was changed or damaged. The build needs {RIGHT}",
            f'if you have only the disc or an older update, install update {ABOUT["UPDATE"]} on your console and dump the game again']


def told(what: str, names: list[str]) -> list[str]:
    return [f"{what}: {', '.join(names[:TOLD])}{f' and {len(names) - TOLD} more' if len(names) > TOLD else ''}"] if names else []


def disc_problems(disc: Path) -> list[str]:
    try:
        number = disc_in(disc).number
    except (OSError, ValueError, KeyError, struct.error):
        return [f"{DISC_ABOUT} is missing or damaged, it says which disc this is"]
    return [] if number in ABOUT["DISCS"].split() else [f'the game does not know the disc {number}. It knows {", ".join(ABOUT["DISCS"].split())}']


def speech_problems(disc: Path) -> list[str]:
    if kept_speech(disc):
        return []
    there = [path.name.removesuffix(SPEECH_END) for path in sorted((disc / SPEECH).glob(f"*{SPEECH_END}"))]
    if there:
        return [f'KEEP_SPEECH leaves no speech. This disc has {", ".join(there)}']
    return [f"there is no speech in {SPEECH}, at least one file named like english{SPEECH_END} is needed"]


def is_cut(path: Path) -> bool:
    try:
        return path.stat().st_size < archive_size(path)
    except (ValueError, struct.error):
        return True


def file_problems(disc: Path) -> list[str]:
    names = [*needed_files(), f'sce_sys/{ABOUT["ICON"]}']
    missing = [name for name in names if not (disc / name).is_file()]
    archives = [disc / name for name in names if name.endswith(".psarc") and name not in missing] + kept_speech(disc)
    cut = [str(path.relative_to(disc)) for path in archives if is_cut(path)]
    return disc_problems(disc) + told("these files are missing", missing) + told("these archives are cut short or damaged, copy them again", cut) + speech_problems(disc)


def movies_of_another_size(disc: Path) -> list[str]:
    return [name for name, size in needed_files().items() if name.endswith(ABOUT["MOVIE_FILES"].removeprefix("*")) and (disc / name).stat().st_size != size]


def used(folder: Path) -> int:
    if not folder.is_dir():
        return 0
    return int(subprocess.run(["du", "-sk", str(folder)], capture_output=True, text=True, check=True).stdout.split()[0]) * 1024


def left(planned: int, folder: Path) -> int:
    return max(planned * GB - used(folder), 0)


def room(needed: int, free: int) -> str:
    return f"{math.ceil(needed / GB)} GB needed, {free // GB} GB free"


def space_problems(disc: Path, work: Path, out: Path) -> list[str]:
    speech = math.ceil(sum(path.stat().st_size for path in kept_speech(disc)) / GB)
    docker = left(WORK_GB, work) + (0 if os.environ["IMAGE_READY"] == "1" else IMAGE_GB * GB)
    full = os.environ.get("KEEP_FULL_MIPS") == "1"
    packed = out / "sd" / "switch" / ABOUT["APP"] / "game"
    if not full and not (packed / "zero-mips.done").is_file():
        # Before compacting, all archives still contain full textures. Allow for
        # one temporary replacement as well, even when reusing a full build.
        largest = max((p.stat().st_size for p in packed.rglob("*.psarc.lz4b")), default=0)
        card = max(left(COMPACT_WORK_GB + speech, out / "sd"), largest)
    else:
        card = left((FULL_MIPS_CARD_GB if full else CARD_GB) + speech, out / "sd")
    docker_free = min(shutil.disk_usage(work).free, int(os.environ["DOCKER_FREE"]))
    card_free = shutil.disk_usage(out).free
    if os.environ["SAME_DISK"] == "1":
        free = min(docker_free, card_free)
        return [f"not enough free disk space: {room(docker + card, free)}"] if free < docker + card else []
    problems = []
    if docker_free < docker:
        problems.append(f"not enough free space on the disk where Docker keeps its data: {room(docker, docker_free)}")
    if card_free < card:
        problems.append(f"not enough free space in the folder for the result: {room(card, card_free)}. To use another disk, write its "
                        "folder after the folder of the game")
    return problems


def memory_problems() -> list[str]:
    total = os.sysconf("SC_PHYS_PAGES") * os.sysconf("SC_PAGE_SIZE")
    if total >= MEMORY_GB * GB:
        return []
    return [f'not enough memory for Docker: 8 GB needed, {total // GB} GB given. How to give it more: docs/building.md, "Problems"']


def refuse(title: str, problems: list[str]) -> None:
    if problems:
        raise SystemExit(f"{title}\n  " + "\n  ".join(problems))


def check_files(folder: Path) -> Path:
    discs = discs_in(folder)
    problems = folder_problems(folder, discs) if len(discs) != 1 else executable_problems(discs[0] / EXECUTABLE) + file_problems(discs[0])
    refuse("Something is wrong with the folder of your game:", problems + ['what it must hold: docs/building.md, "Your game files"'] if problems else [])
    for line in told("these movies have another size than on the disc the port was made with, copy them again if one of them ends too early", movies_of_another_size(discs[0])):
        print(f"Note: {line}")
    return discs[0]


def check(folder: Path, work: Path, out: Path) -> None:
    disc = check_files(folder)
    refuse("The build cannot start:", space_problems(disc, work, out) + memory_problems())
    print("Your game files are complete, and there is room for the build.")


def main() -> None:
    parser = argparse.ArgumentParser(description="Checks the files of the player's game and the room for the build.")
    commands = parser.add_subparsers(dest="command", required=True)
    checking = commands.add_parser("check")
    checking.add_argument("folder", type=Path)
    checking.add_argument("work", type=Path)
    checking.add_argument("out", type=Path)
    commands.add_parser("files").add_argument("folder", type=Path)
    finding = commands.add_parser("find")
    finding.add_argument("folder", type=Path)
    args = parser.parse_args()
    if args.command == "check":
        check(args.folder, args.work, args.out)
    elif args.command == "files":
        check_files(args.folder)
        print("Your game files are complete.")
    else:
        print(discs_in(args.folder)[0])


if __name__ == "__main__":
    main()
