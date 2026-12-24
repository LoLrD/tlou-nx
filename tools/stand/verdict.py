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
    "stand": "the stand itself failed",
}
TROUBLE = re.compile(r"STAND TROUBLE (\w+): (.*)")
TIME = re.compile(r"^\[ *(\d+\.\d+)\]")
COUNTS = re.compile(r"STAND: (\d+ draws, .*)")
LAST_SECONDS = 30
SHADERS = {"the shaders of the whole game": "shaders: the whole set from", "the small set of the program": "shaders: no whole set at"}


def judge(journal: Path, stages: list[list[str]], shaders: str) -> bool:
    lines = journal.read_text(errors="replace").splitlines()
    text = "\n".join(lines)
    reasons = {}
    for kind, what in TROUBLE.findall(text):
        reasons.setdefault(KINDS.get(kind, kind), []).append(what)
    for line in lines:
        if re.search(r"\] (?:STOP|CRASH):|ASSERTION", line):
            reasons.setdefault("the port stopped", []).append(line)
    if SHADERS[shaders] not in text:
        reasons.setdefault(f"the run did not take {shaders}", []).append("; ".join(re.findall(r"shaders: (.* (?:small|whole) .*)", text)) or "the journal does not say what it took")
    now, reached, last, last_at = 0.0, {}, "no commands were counted", 0.0
    for line in lines:
        found = TIME.match(line)
        now = float(found[1]) if found else now
        for name, mark in stages:
            if mark in line:
                reached.setdefault(name, now)
        if counts := COUNTS.search(line):
            last, last_at = counts[1], now
    last_stage = stages[-1][0]
    if last_stage not in reached:
        reasons.setdefault(f"the run did not get to \"{last_stage}\", so it proves nothing about it", []).append("reached: " + (", ".join(reached) or "nothing"))
    elif last_at - reached[last_stage] < LAST_SECONDS:
        reasons.setdefault(f"the GPU worked too little in \"{last_stage}\"", []).append(f"{max(last_at - reached[last_stage], 0):.0f} s of {LAST_SECONDS}")
    jobs = re.findall(r"STAND JOB (\w+): (\d+) runs", text)
    if not jobs:
        reasons.setdefault("no compute shader ran, so writes past buffers were not looked for", []).append("see out/stand/code")
    print(f"\nWith {shaders}:")
    for name, _ in stages:
        print(f"  {name}: {f'{reached[name]:.0f} s' if name in reached else 'not reached'}")
    print(f"  by {last_at:.0f} s: {last}")
    print(f"  compute shaders run with every address checked: {len({name for name, _ in jobs})}")
    missing = sorted(set(re.findall(r"missing shader (\w+)", text)))
    if missing:
        print(f"  shaders the pack does not have: {len(missing)}, things drawn with them will not be seen: {', '.join(missing[:8])}")
    for reason, all_of in reasons.items():
        print(f"\n  {reason}: {len(all_of)} lines")
        for one in list(dict.fromkeys(all_of))[:5]:
            print(f"    {one}")
    return not reasons


def main() -> int:
    stages = [line.split("|") for line in Path(sys.argv[1]).read_text().splitlines()]
    good = [judge(Path(journal), stages, shaders) for journal, shaders in zip(sys.argv[2:], SHADERS)]
    print("\nYES: this build may go to the console" if all(good) else "\nNO: do not put this build on the console")
    return not all(good)


if __name__ == "__main__":
    sys.exit(main())
