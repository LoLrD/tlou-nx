#!/usr/bin/env python3
import argparse
import csv
import ctypes
import json
import os
import re
import signal
import statistics
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
RUNS = ROOT / "out" / "runs"
MARK = RUNS / "left_memory.json"
UNITS = {"B": 1 / 1048576, "K": 1 / 1024, "M": 1, "G": 1024, "T": 1048576}
MB = 1048576
NOISE = 3
LIMIT_MOST = 600
OUTLIVES_PROCESS = {"_shm_open", "_shmget", "_sem_open"}
VIRTUAL_MACHINE = "OrbStack Helper"
BUILD_LOCK = Path(os.environ["LOCKS"]) / "build.lock" / "owner"
BUSY = "|".join(filter(None, (r"OrbStack Helper|clang|cc1plus|tools/pack$", os.environ["NEIGHBOURS"])))


class RUsageInfoV2(ctypes.Structure):
    _fields_ = [("uuid", ctypes.c_uint8 * 16)] + [
        (name, ctypes.c_uint64)
        for name in (
            "user_time", "system_time", "pkg_idle_wkups", "interrupt_wkups", "pageins", "wired_size",
            "resident_size", "phys_footprint", "proc_start_abstime", "proc_exit_abstime",
            "child_user_time", "child_system_time", "child_pkg_idle_wkups", "child_interrupt_wkups",
            "child_pageins", "child_elapsed_abstime", "diskio_bytesread", "diskio_byteswritten",
        )
    ]


LIBC = ctypes.CDLL("/usr/lib/libSystem.dylib")


def output(*args: str) -> str:
    return subprocess.run(args, capture_output=True, text=True, check=True).stdout


def footprint(pid: int) -> float:
    info = RUsageInfoV2()
    if LIBC.proc_pid_rusage(pid, 2, ctypes.byref(info)) != 0:
        return 0.0
    return info.phys_footprint / MB


def unowned_once() -> float:
    stat = output("vm_stat")
    page = int(re.search(r"page size of (\d+) bytes", stat)[1])
    names = ("Anonymous pages", "Pages stored in compressor")
    pages = sum(int(re.search(rf"{name}:\s+(\d+)", stat)[1]) for name in names)
    rows = re.findall(r"^([\d.]+)([BKMGT])\S*\s+(.*)$", output("top", "-l", "1", "-n", "10000", "-stats", "mem,command"), re.M)
    return pages * page / MB - sum(float(size) * UNITS[unit] for size, unit, name in rows if not name.startswith(VIRTUAL_MACHINE))


def unowned(count: int = 3) -> tuple[float, float]:
    samples = []
    for _ in range(count):
        samples.append(unowned_once())
        time.sleep(1)
    return statistics.median(samples), max(samples) - min(samples)


def outliving_calls(program: str) -> set[str]:
    return OUTLIVES_PROCESS & set(output("nm", "-u", program).split())


def busy_neighbours() -> bool:
    rows = re.findall(r"^\s*([\d.]+)\s+(.*)$", output("ps", "-Ao", "pcpu,comm"), re.M)
    return any(float(cpu) > 25 and re.search(BUSY, name) for cpu, name in rows)


def build_runs() -> bool:
    if busy_neighbours():
        return True
    try:
        os.kill(int(re.search(r"^pid (\d+)", BUILD_LOCK.read_text(), re.M)[1]), 0)
    except (FileNotFoundError, ProcessLookupError):
        return False
    return True


def boot_time() -> int:
    return int(re.search(r"sec = (\d+)", output("sysctl", "-n", "kern.boottime"))[1])


def stop(process: subprocess.Popen) -> None:
    if process.poll() is None:
        os.killpg(process.pid, signal.SIGKILL)
        process.wait()


def watch(process: subprocess.Popen, args: argparse.Namespace, folder: Path) -> tuple[str, float]:
    start = time.monotonic()
    peak = 0.0
    with (folder / "memory.csv").open("w", newline="") as file:
        rows = csv.writer(file)
        rows.writerow(("second", "mb"))
        while process.poll() is None:
            second = time.monotonic() - start
            used = footprint(process.pid)
            peak = max(peak, used)
            rows.writerow((round(second, 1), round(used)))
            file.flush()
            if used > args.limit_mb:
                stop(process)
                return f"stopped: {used:.0f} MB is over the limit of {args.limit_mb} MB", peak
            if second >= args.seconds:
                stop(process)
                return f"stopped after {args.seconds} s", peak
            time.sleep(min(args.every, max(0.1, args.seconds - second)))
    return f"exited by itself with code {process.returncode}", peak


def left_after(before: float, limit: float, noisy: bool) -> float:
    left = 0.0
    for pause in (3,) if noisy else (3, 5, 10, 10, 15):
        time.sleep(pause)
        left = unowned()[0] - before
        if left <= limit:
            break
    return left


def still_taken() -> bool:
    if not MARK.exists():
        return False
    mark = json.loads(MARK.read_text())
    if mark["boot"] != boot_time():
        return False
    if "before_mb" not in mark:
        print(f"NOT STARTED: an earlier run left memory taken, the level before it is not known: {MARK.read_text().strip()}", file=sys.stderr)
        return True
    left = unowned(5)[0] - mark["before_mb"]
    if left > mark["limit_mb"]:
        print(f"NOT STARTED: {mark['run']} left memory taken and {left:.0f} MB of it are still there, {mark['limit_mb']} MB allowed", file=sys.stderr)
        return True
    MARK.unlink()
    print(f"the memory is back: {left:+.0f} MB against the level before {mark['run']}, {mark['limit_mb']} MB allowed")
    return False


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("name")
    parser.add_argument("--seconds", type=float, default=90)
    parser.add_argument("--every", type=float, default=5)
    parser.add_argument("--limit-mb", type=int, default=7168)
    parser.add_argument("--left-mb", type=int, default=200)
    if "--" not in sys.argv:
        parser.error("the command goes after --")
    cut = sys.argv.index("--")
    args = parser.parse_args(sys.argv[1:cut])
    command = sys.argv[cut + 1:]
    if still_taken():
        return 75
    calls = outliving_calls(command[0])
    if calls:
        print(f"NOT STARTED: {command[0]} can leave memory after it dies: {', '.join(sorted(calls))}", file=sys.stderr)
        return 75
    folder = RUNS / args.name
    folder.mkdir(parents=True, exist_ok=True)
    shots = folder / "shots"
    shots.mkdir(exist_ok=True)
    for old in (*shots.glob("[0-9]*.png"), *shots.glob("frame/[0-9]*.png")):
        old.unlink()
    noisy = build_runs()
    before, spread = unowned(5)
    limit = min(max(args.left_mb, round(NOISE * spread)), LIMIT_MOST)
    with (folder / "stdout.txt").open("wb") as out, (folder / "stderr.txt").open("wb") as err:
        process = subprocess.Popen(command, stdout=out, stderr=err, start_new_session=True, env={**os.environ, "SHOT_FOLDER": str(shots)})
        try:
            ending, peak = watch(process, args, folder)
        finally:
            stop(process)
    left = left_after(before, limit, noisy)
    noisy = noisy or build_runs()
    rough = ", rough: heavy work ran beside it" if noisy else ""
    print(f"{args.name}: {ending}; peak {peak:.0f} MB; left without an owner {left:+.0f} MB, {limit} MB allowed{rough}")
    if left > limit and not noisy:
        MARK.write_text(json.dumps({"boot": boot_time(), "run": args.name, "before_mb": round(before), "left_mb": round(left), "limit_mb": limit}))
        print("THE RUN LEFT MEMORY TAKEN: no more runs until the level before it is back or the Mac restarts", file=sys.stderr)
        return 70
    return 70 if "over the limit" in ending else 0


if __name__ == "__main__":
    sys.exit(main())
