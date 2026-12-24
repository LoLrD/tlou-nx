# tlou-nx

The Last of Us Remastered (PS4) on the Nintendo Switch, on a base meant to serve other PS4 games.

The game's x86-64 code is translated to C ahead of time, a runtime takes the place of the PS4 system libraries, and the
game's GPU commands are translated straight to deko3d. A Mac build with a Metal output is there for development only.

**No game is included, and nothing made from it.** You need your own copy.

## Layout

| Folder | What it holds |
| --- | --- |
| `base/recomp` | x86-64 to C translator |
| `base/runtime` | memory, threads, fibers, files, sound, controller, PS4 system functions |
| `base/platform` | the only code that calls macOS or Horizon |
| `base/gpu/pm4` | PS4 GPU command decoding, texture layouts |
| `base/gpu/dk`, `base/gpu/metal` | output: deko3d for the Switch, Metal for the Mac |
| `base/third_party` | shader translator, sound decoder |
| `games/tlou` | addresses, patches, native functions, settings and scripts of this game |
| `tools` | builds, runs, checks |
| `docs` | how the base works and how to add a game |

`base` never names a game or one of its addresses; `tools/check_base.py` checks it.

## License

GPL-3.0-or-later. Parts taken from other projects keep their own notices, listed in `THIRD_PARTY_NOTICES.md`.
