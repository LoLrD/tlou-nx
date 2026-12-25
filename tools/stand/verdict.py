#!/usr/bin/env python3
import re
import sys
from pathlib import Path

KINDS = {
    "lists": "the command list is broken",
    "cache": "the GPU can read an old command from its cache",
    "address": "the GPU is sent to memory it was never given",
    "size": "a buffer or a call is larger than allowed",
    "alignment": "a wide read is not aligned",
    "program": "a program is not where it should be",
    "writes": "a shader writes past its buffer",
    "samples": "a count of pixels did not reach the game",
    "stand": "the stand itself failed",
}
TROUBLE = re.compile(r"STAND TROUBLE (\w+): (.*)")
TIME = re.compile(r"^\[ *(\d+\.\d+)\]")
COUNTS = re.compile(r"STAND: (\d+ draws, .*)")
RUNS = {
    "whole": ("the shaders of the whole game", r"shaders: the whole set from", 30),
    "small": ("the small set of the program", r"shaders: no whole set at", 30),
    "long": ("few shaders kept, the long way", r"made and [1-9]\d* dropped", 200),
    "plain": ("every switch at its older way", r"setting \w+ = 0 from the environment", 30),
    "movie": ("a movie", r"movie decoder for", 40),
    "continue": ("a saved game continued", r"(?s)\A(?!.*save dialog: mode).*Switching world: from core to world-", 60),
    "measure": ("the port measuring by itself", r"MEASURE the saves are as they were", 100),
    "sizes": ("the size of the scene changed in the menu", r"scene: \d+x\d+ on a screen", 120),
    "scale": ("the port measuring every size of the scene", r"MEASURE the saves are as they were", 100),
}
SWITCH = re.compile(r"^([A-Z_]+=\d+)$", re.M)
SCENE = re.compile(r"scene: (\d+x\d+) on a screen")
SIZES, CHANGES = 6, 26
HELD = (("MB of memory", re.compile(r"host footprint (\d+) MB"), 50), ("KB of code of shaders", re.compile(r"(\d+) KB of code"), 1024))


def sizes_problems(lines: list[str]) -> dict[str, list[str]]:
    seen, held = [], {}
    for line in lines:
        if found := SCENE.search(line):
            seen.append(found[1])
        for name, pattern, _ in HELD:
            if seen and (found := pattern.search(line)):
                held.setdefault((name, seen[-1]), []).append((len(seen), int(found[1])))
    problems = {}
    if len(seen) <= CHANGES or len(set(seen)) < SIZES:
        problems["the size of the scene did not change as asked"] = [f"{max(len(seen) - 1, 0)} changes of {CHANGES}, {len(set(seen))} sizes of {SIZES}: {', '.join(sorted(set(seen)))}"]
    for name, _, most in HELD:
        values = held.get((name, seen[-1]), []) if seen else []
        first = [value for visit, value in values if visit == values[0][0]]
        if not values or values[0][0] == values[-1][0]:
            problems.setdefault("what the changes leave behind is not known", []).append(f"no two visits with {name}")
        elif values[-1][1] - first[-1] > most:
            problems.setdefault("every change of the size leaves something behind", []).append(f"{first[-1]} {name} at {seen[-1]} at first, {values[-1][1]} after the last change")
    return problems


def judge(name: str, journal: Path, stages: list[list[str]], switches: list[str]) -> bool:
    title, needed, least = RUNS[name]
    if not journal.exists():
        print(f"\nWith {title}:\n  the run did not start, so it proves nothing")
        return False
    lines = journal.read_text(errors="replace").splitlines()
    text = "\n".join(lines)
    reasons = {}
    for kind, what in TROUBLE.findall(text):
        reasons.setdefault(KINDS.get(kind, kind), []).append(what)
    for line in lines:
        if re.search(r"\] (?:STOP|CRASH):|ASSERTION", line):
            reasons.setdefault("the port stopped", []).append(line)
        if re.search(r"\] BROKEN (?!shader)", line):
            reasons.setdefault("the port found itself broken", []).append(line)
    if not re.search(needed, text):
        reasons.setdefault("the journal does not show what this run is for", []).append(f"no line like {needed}")
    for switch in switches:
        if f"setting {switch.replace('=', ' = ')} from the environment" not in text:
            reasons.setdefault("the port does not know a switch, so its older way was not tried", []).append(switch)
    now, reached, last, last_at = 0.0, {}, "no commands were counted", 0.0
    for line in lines:
        found = TIME.match(line)
        now = float(found[1]) if found else now
        for stage, mark in stages:
            if mark in line:
                reached.setdefault(stage, now)
        if counts := COUNTS.search(line):
            last, last_at = counts[1], now
    last_stage = stages[-1][0]
    if last_stage not in reached:
        reasons.setdefault(f"the run did not get to \"{last_stage}\", so it proves nothing about it", []).append("reached: " + (", ".join(reached) or "nothing"))
    elif last_at - reached[last_stage] < least:
        reasons.setdefault(f"the GPU worked too little in \"{last_stage}\"", []).append(f"{max(last_at - reached[last_stage], 0):.0f} s of {least}")
    jobs = re.findall(r"STAND JOB (\w+): (\d+) runs", text)
    if not jobs:
        reasons.setdefault("no compute shader ran, so writes past buffers were not looked for", []).append("see out/stand/code")
    print(f"\nWith {title}:")
    for stage, _ in stages:
        print(f"  {stage}: {f'{reached[stage]:.0f} s' if stage in reached else 'not reached'}")
    print(f"  by {last_at:.0f} s: {last}")
    print(f"  compute shaders run with every address checked: {len({name for name, _ in jobs})}")
    if name == "sizes":
        reasons.update(sizes_problems(lines))
    missing = sorted(set(re.findall(r"missing shader (\w+)", text)))
    if missing and name != "small":
        reasons["the pack of the whole game has no such shaders"] = missing
    if missing:
        print(f"  shaders the pack does not have: {len(missing)}, things drawn with them will not be seen: {', '.join(missing[:8])}")
    broken = sorted(set(re.findall(r"BROKEN shader (\w+)", text)))
    if broken:
        print(f"  shaders the pack has without code: {len(broken)}, things drawn with them will not be seen: {', '.join(broken[:8])}")
    for reason, all_of in reasons.items():
        print(f"\n  {reason}: {len(all_of)} lines")
        for one in list(dict.fromkeys(all_of))[:5]:
            print(f"    {one}")
    return not reasons


def stages_of(path: str) -> list[list[str]]:
    return [line.split("|") for line in Path(path).read_text().splitlines()]


def main() -> int:
    good = []
    for run in sys.argv[3:]:
        name, scenario, settings = run.split("=")
        chosen = Path(sys.argv[2], f"{settings}.env")
        switches = [switch for switch in SWITCH.findall(chosen.read_text()) if not switch.startswith("STAND_")] if chosen.exists() else []
        good.append(judge(name, Path(f"{sys.argv[1]}-{name}/stdout.txt"), stages_of(f"{sys.argv[2]}/{scenario}.stages"), switches))
    print("\nYES: this build may go to the console" if all(good) else "\nNO: do not put this build on the console")
    return not all(good)


if __name__ == "__main__":
    sys.exit(main())
