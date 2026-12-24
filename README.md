# tlou-nx

The Last of Us Remastered, the PS4 version, running on the first Nintendo Switch.

It is not an emulator. The game's code is translated to C once, on a computer, and compiled for the Switch like any other
program. A small runtime does what the PS4 system did, and the game's drawing commands go straight to the Switch GPU through
deko3d. The same code also runs on a Mac, only to make work on the port faster.

Most of it knows nothing about this game, so that other PS4 games can use it later.

**No game is included, and nothing made from it.** You need your own copy.

## Layout

| Folder | What it holds |
| --- | --- |
| `base/recomp` | x86-64 to C translator |
| `base/runtime` | memory, threads, fibers, files, sound, controller, PS4 system functions |
| `base/menu` | settings menu over the picture, frame counter |
| `base/platform` | the only code that calls macOS or Horizon |
| `base/gpu/pm4` | PS4 GPU command decoding, texture layouts |
| `base/gpu/dk`, `base/gpu/metal` | output: deko3d for the Switch, Metal for the Mac |
| `base/third_party` | shader translator, sound decoder |
| `games/tlou` | `game.env` with the facts of this game, its patches, native functions, settings and scripts |
| `tools` | builds, runs, checks |
| `docs` | how the base works and how to add a game |

`base` and `tools` never name a game, its functions or its shaders; `tools/check_base.py` checks it before every commit after
`git config core.hooksPath tools/hooks`.

## More

- [How the base works](docs/architecture.md)
- [Porting a game](docs/porting.md), from a dump to the first frame and the console
- [Debugging](docs/debugging.md): crashes, pictures, time, scratch copies

## License

GPL-3.0-or-later. Parts taken from other projects keep their own notices, listed in `THIRD_PARTY_NOTICES.md`.
