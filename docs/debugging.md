# Debugging

## Where to look

| What | Where |
| --- | --- |
| Journal of a Mac run | `out/runs/<name>/stdout.txt` |
| Journal of the console | `/switch/<APP>/log.txt`, the one before it is `log-before.txt` |
| Bring the journal, profile and crash report | `tools/switch/console.sh log` |

The game prints its own checks: look for `ASSERTION`. The base adds `STOP`, `CRASH` and `NOT WRITTEN`.

## Crashes

On the Mac the call stack has names. For a console report, with the ELF that is on the console:

```bash
python3 tools/switch/crash.py out/console/<folder>/<report>.log
```

A function name `f_0123456` is an address of the game. To read its x86 code:

```bash
../venv/bin/python tools/disasm.py 123456
```

To look inside, put the address in `config/replaced.txt` and write the function in `natives`; the original is still there as
`f_0123456_original`.

## Pictures

- `SHOT_EVERY=60` saves every 60th frame, `python tools/mac/sheet.py <run> [how many last]` puts them on one sheet.
- `WATCH_SECOND=40` or `WATCH_SCENE=1` saves every pass of one frame to `shots/frame` and describes each call in the journal:
  shader, buffers, images.
- `SKIP_SHADER=0x…` leaves one shader out. `TRACE_WRITE=0x…` prints who writes to an address on the GPU.

The Mac shares the command decoder, the hazards and the shader translator with the Switch. Shader compilation, constants,
image layout, waits and memory are different, so an error there shows only on the console.

## Time

- `frame time` and `GPU busy` in the console journal are the numbers to trust.
- `GPU frame` lists the time of one frame, once in `GPU_WATCH` frames, in two kinds by turns. A mark makes the GPU finish all
  compute before it, so there is one mark for a run of calls, not for a call. `every shader apart`: a run is neighbouring calls of
  one shader; two shaders that would run together are timed one after the other. `compute that ran together`: a run is every
  dispatch up to the next wait, listed under its first shader; this is what that work costs in an ordinary frame. The time the
  GPU stood between two batches is counted apart, not in the call after it.
- `PROFILE_SECONDS=10` writes a profile of functions, `python3 tools/switch/hot.py out/console/<folder>/profile.bin` reads it.
- On the Mac: `tools/mac/profile.sh gpu_main 2 30` while the game runs.

## Runs on the Mac

`tools/mac/run.sh <name> [--seconds 90]` waits for its turn, watches memory and stops the game in time. Any setting of
`base/platform/settings.h` goes in front of it. After `--` you can give another program and image.

## Queues

Everything heavy waits for its turn by itself: `tools/mac/queues.sh`. Runs have one queue, big builds, translation, shader
packing and linking for the Switch another, both shared through `LOCKS` with other projects. Builds of up to 40 steps and runs
with `SHORT=1` have a third, shared only by the copies of this repository, and never wait for the big ones. A big build waits
for the end of a run. All of it has a low priority. When memory is short a script waits for it up to 20 minutes, without holding
a place; a run wants 30 % of it free. `JOBS` in `local.env` is the number of threads of a big build. Give any other heavy command to `tools/mac/build_lane.sh <label> <command>`. A script that already holds a queue does not wait for another. The
place is freed when the script ends or is killed.

## Scratch copy

```bash
tools/copy.sh <name>
```

makes a folder next to this one, on a branch of the same name, with its own saves and its own builds. Files are cloned, so it
takes little room and nothing is built again. The game's data is shared and must not be changed. Take fresh changes with
`git pull --rebase origin main`, give yours away with `git diff origin/main`.
