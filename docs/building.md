# Building The Last of Us for the Switch

From your own copy of the game to the card of the console, one command after another.

**Not checked from beginning to end on a clean Mac.** Every step is what we run ourselves, on macOS with Apple silicon, but nobody
has walked the whole way on a computer that had nothing yet. When a step fails, open an issue with its last lines.

Everything made here holds the code and the data of the game. It is for you alone, see
[Keeping it clean](../README.md#keeping-it-clean).

## 1. Folders

The port expects a few folders beside it, so give it a folder of its own:

```
tlou/
  tlou-nx/          this repository
  data/CUSA00557/   your copy of the game: eboot.bin, sce_sys, sce_module, build and the rest
  sysroot/          headers of the Switch, step 2
  venv/             Python, step 2
```

The game is disc `CUSA00557` with update 1.11, both in one folder, decrypted. `eboot.bin` stays in its SELF wrapper. Check that it
is the right one:

```bash
shasum -a 256 ../data/CUSA00557/eboot.bin
```

It must say `31f3b0d120803878d10a7184d139c545de334394dd7dd6ca6058a7c995e484a7`. With another file the build goes wrong.

Run every command below in the folder of the repository.

## 2. Tools, one time

You need the command line tools of Xcode, [Homebrew](https://brew.sh), [Docker](https://docs.docker.com/desktop/setup/install/mac-install/)
and the [Vulkan SDK](https://vulkan.lunarg.com/sdk/home#mac) in its usual folder, `~/VulkanSDK`. Then:

```bash
brew install ninja cmake ccache lz4 ffmpeg python
```

```bash
python3 -m venv ../venv && ../venv/bin/pip install iced-x86 numpy cryptography pillow
```

The headers of the Switch come out of the image of devkitPro:

```bash
mkdir -p ../sysroot/devkitA64 ../sysroot/libnx ../sysroot/portlibs/switch
```

```bash
docker run --rm -v "$PWD/../sysroot:/out" devkitpro/devkita64:20260219 bash -c 'cd /opt/devkitpro && cp -r devkitA64/aarch64-none-elf devkitA64/lib /out/devkitA64/ && cp -r libnx/include libnx/switch.specs /out/libnx/ && cp -r portlibs/switch/include /out/portlibs/switch/'
```

## 3. Pack the game

The archives are packed again so that the console reads them faster, and the movies become smaller. The game goes from 34 GB to 26.

```bash
tools/pack/pack_game.sh
```

```bash
tools/pack/movies.sh
```

Both can be stopped and started again, they go on from where they were.

## 4. Translate and compile

The code of the game becomes C in `generated`, then a program for the Switch, not linked yet:

```bash
GENERATE=1 tools/mac/build.sh switch
```

Large textures are read smaller, or the memory of the console is not enough. This makes the list of what to change:

```bash
../venv/bin/python games/tlou/scripts/smaller_textures.py
```

## 5. Shaders

The longest step. Every shader of the game is found in its files and compiled for the GPU of the Switch, about 145 thousand
variants. Making the set again took us about twenty minutes, the first time takes longer.

```bash
tools/shaders/pack.sh
```

`not checked against the states met in the game` at the end is not an error. It is about records from our own runs.

## 6. The program

```bash
tools/switch/link.sh
```

The result is `out/switch/tlou-nx.nro`.

## 7. The icon on the HOME menu

Started from its own icon, the game gets all four cores of the processor. From the homebrew menu it gets three and is slower.

The icon is a small NSP made on your computer. It needs `prod.keys`, the keys of your own console, in `~/.switch/prod.keys`. Only
`header_key` and `key_area_key_application_00` are read from the file, and nothing is stored.

```bash
tools/switch/forwarder.sh
```

## 8. The card

```bash
tools/switch/card.sh
```

It says when something is missing. Then:

1. copy the folder `out/card/switch/tlou-nx` to `/switch` on the card;
2. install `out/card/The Last of Us Remastered.nsp` with an installer of your choice, the console needs signature patches for it;
3. start the game from its icon.

Saves, `tlou-nx.toml` with the settings and `log.txt` are in `/switch/tlou-nx` too.

## After an update of the port

```bash
GENERATE=1 tools/mac/build.sh switch && tools/shaders/pack.sh && tools/switch/link.sh
```

Copy two files to `/switch/tlou-nx`, always both: `out/switch/tlou-nx.nro`, and `out/shaders/all.bin` under the name
`tlou-nx-shaders.bin`. Saves and settings stay.
