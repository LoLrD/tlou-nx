# Building The Last of Us for the Switch

You build the game yourself, from your own copy. One command does everything: it checks your files, builds the game and makes a
folder for the SD card.

> [!NOTE]
> People have built the game with this command on Windows, Linux and a Steam Deck. The sizes below are estimates. If a step fails, please
> [open an issue](https://github.com/LoLrD/tlou-nx/issues/new) with the last lines on your screen and your system (Windows, Linux
> or macOS, Intel or ARM). Do not attach files of the game or anything the build made.

Everything made here holds the code and the data of the game. It is for you alone, see
[Keeping it clean](../README.md#keeping-it-clean).

## What you need

- Your own copy of The Last of Us Remastered for the PS4, from any region, with update **1.11**, see
  [Your game files](#your-game-files).
- A computer with Windows, Linux or macOS, **16 GB** of memory and about **46 GB** of free disk space besides the game itself, more
  for a disc with many languages, see [Languages](#languages).
- **Docker**, installed and running: [Docker Desktop](https://www.docker.com/products/docker-desktop/) on Windows and macOS,
  [Docker Engine](https://docs.docker.com/engine/install/) on Linux.
- A first generation Switch that can run homebrew, and about 23 GB free on its SD card with the default build and two languages of speech.

## Your game files

One folder with the files of the game, decrypted and unpacked on your own console, about 50 GB:

```
any name/
  eboot.bin
  data.psarc
  patch.psarc
  build/ps4/main/     the levels, the sound and the movies
  sce_module/
  sce_sys/
```

- The game and its update must be **together**. If you have them in two folders, copy the files of the update over the files of
  the game and let them replace the old ones.
- Leave `eboot.bin` as the dump made it. The port knows the places of update **1.11** by heart, so another version will not do. It
  does not matter which program made the dump: the build looks at the code of the game inside the file. A copy with the known fan
  fix for the crash when a thrown thing hits somebody is fine too.

The command checks all of this before it starts, and never changes your files.

### Languages

The program of the game is the same on every disc. It takes its languages from the number of the disc, and so does the port:

| Disc | Texts |
| --- | --- |
| `CUSA00556` | English, French, Italian, German, Spanish, Danish, Portuguese, Dutch, Finnish, Norwegian, Swedish, Greek, Czech, Turkish |
| `CUSA00557` | English, Russian, Polish |
| `CUSA00552`, `CUSA00553` | English, French, Spanish of Latin America, Brazilian Portuguese |
| `CUSA00554`, `CUSA00555` | English, Japanese |
| `CUSA00559`, `CUSA00560` | English, Korean, Chinese |
| `CUSA00558` | the languages of `CUSA00556` and `CUSA00557` together |

**Only `CUSA00557` has been tried.** The other discs go through the same steps and wait for their owners: if you have
one, please tell us how it went. The names of the buttons of the Switch in the hints of the other languages are our own translations, nobody
has checked them in the game either.

At its first start the game asks for the language. That of the console is chosen beforehand when the disc has it, English otherwise. The
Switch itself has no Danish, Norwegian, Finnish, Swedish, Greek, Czech, Polish or Turkish: find them in this list, the game remembers
the choice. With saves from an earlier build it does not ask: its main menu then offers the language of the console on a button. The
settings of the port are in English and Russian.

The voices are files in `build/ps4/main/sound1/streams/speech`, one for every language, 1.2 to 1.5 GB each. A language without a file
of its own speaks English. All voices for the story are packed, those of the multiplayer are not, the port does not run it. To
keep only some of them, name them in `KEEP_SPEECH`, as their files are called:

```bash
KEEP_SPEECH=english,german ./build.sh "/path/to/The Last of Us"
```

In PowerShell: `$env:KEEP_SPEECH = 'english,german'`, then the usual command. Voices packed by an earlier build stay in the result folder,
delete their files there yourself.

## Build

1. Get this repository: `git clone https://github.com/LoLrD/tlou-nx.git`, or Code > Download ZIP on its page and unpack it.
2. Open a terminal in its folder, the one with `build.sh` and `build.ps1` in it. On Windows: open the folder in File Explorer,
   click the address bar, type `powershell` and press Enter.
3. Run one command with the path to your game.

Windows (PowerShell):

```powershell
powershell -ExecutionPolicy Bypass -File build.ps1 "D:\The Last of Us"
```

Linux and macOS:

```bash
./build.sh "/path/to/The Last of Us"
```

That is all. The command:

1. checks Docker, your files and the free space, and says in plain words what is wrong;
2. prepares the build tools, one time, this needs the internet;
3. translates the code of the game and compiles it;
4. packs the archives of the game so that the console reads them faster;
5. decodes the long sounds behind the crowded places, so that the console does not have to;
6. translates the shaders, the longest step;
7. puts the program together;
8. makes the movies smaller.

The first build takes hours. You can stop it with Ctrl+C or turn the computer off: the same command goes on from where it stopped.

When it says "Ready", the folder for the SD card is `out/sd/switch`. To put it on another disk, write a second folder after the
first one: `./build.sh "/path/to/The Last of Us" "/path/to/another disk"`.

The default build drops the highest texture mip levels to fit the Switch's memory and save space. Allow about 25 GB in the
result folder while packing, even though about 23 GB go on the card, both with two languages of speech. For testing full textures,
set the environment variable `KEEP_FULL_MIPS=1` (`$env:KEEP_FULL_MIPS = '1'` in PowerShell) and give the build a new result folder.
Full textures take about 29 GB on the card and can exceed the Switch's memory. The build reuses an existing result folder in
this mode only if it can confirm that the archives were packed with full mips.

## Install

1. Copy the folder `out/sd/switch` to the root of the SD card. It holds:

   ```
   switch/tlou-nx/tlou-nx.nro            the program
   switch/tlou-nx/tlou-nx-shaders.bin    its shaders
   switch/tlou-nx/game/                  your game, packed for the Switch
   ```

2. Start it from its own icon on the HOME menu, see below, or from the Homebrew Menu. Open the Homebrew Menu by holding R while you
   start a game, not from the album: the album gives a program far less memory.

Saves, `tlou-nx.toml` with the settings and `log.txt` appear in `/switch/tlou-nx` too.

## The icon on the HOME menu

Started from its own icon, the game gets all four cores of the processor. From the Homebrew Menu it gets three and is slower.

The icon is a small NSP made on your computer. It needs `prod.keys`, the keys of your own console. Only `header_key` and
`key_area_key_application_00` are read from the file, and nothing is stored. After the build:

```powershell
powershell -ExecutionPolicy Bypass -File build.ps1 -Icon "D:\prod.keys"
```

```bash
./build.sh --icon "/path/to/prod.keys"
```

If you gave the build a second folder for the result, give it here too: `-Result "E:\folder"` on Windows, or a second path after
the keys on Linux and macOS.

Install `out/sd/The Last of Us Remastered.nsp` with an installer of your choice, the console needs signature patches for it. Do it
once: the icon starts the program from the card, so a new build only replaces the files there. Never share the NSP or the keys.

## After an update of the port

`git pull`, or download the ZIP again and unpack it over the old folder, then the same command. It does again only what changed.

Copy from `out/sd/switch/tlou-nx` to `/switch/tlou-nx` on the card:

- `tlou-nx.nro` and `tlou-nx-shaders.bin`, **always both**: a program and shaders from different builds do not fit together;
- if you come from 0.1.0, `game/ready-sounds.bin` too, about 0.8 GB, into the folder `game`. The game sounds the same without it,
  only runs slower.

Everything else in the folder `game`, saves and settings stay.

From 0.1.4 or older to 0.2.0 the build tools are new and every shader is compiled again, so this build takes almost as long as the
first one.

If you come from 0.1.2, the build also makes the archives in the result folder smaller, about 23 GB instead of 29. Copy the folder
`game` again if you want that space on the card, the old archives work with the new program too.

## Free the disk space again

What the build keeps for the next time, about 10 GB, is inside Docker. If you do not plan to build again:

```bash
docker volume rm tlou-nx-work
```

```bash
docker image rm tlou-nx-build
```

## Problems

The command names most problems itself. A few need more words:

- **"not enough memory for Docker"**: on Windows and macOS Docker gets only a part of the memory of the computer.
  - macOS: Docker Desktop > Settings > Resources, set at least 8 GB, 12 is better.
  - Windows: make a text file `.wslconfig` in your user folder (`C:\Users\you`) with the two lines below, run `wsl --shutdown` and
    start Docker Desktop again.

    ```
    [wsl2]
    memory=12GB
    ```
- **The computer slows to a crawl while building**: let the build do fewer things at once. Linux and macOS:
  `JOBS=2 ./build.sh "/path/to/The Last of Us"`. PowerShell: `$env:JOBS = 2`, then the usual command.
- **A step failed**: the end of its log is on the screen, the whole log is in `out/logs/`. Run the command again. If it fails at the
  same place, [open an issue](https://github.com/LoLrD/tlou-nx/issues/new) with the last lines of that log and your system.

# For developers: step by step on a Mac

This is how we build the port ourselves, on macOS with Apple silicon, without the one command. Nobody has walked this whole way on
a computer that had nothing yet either.

### 1. Folders

The port expects a few folders beside it, so give it a folder of its own:

```
tlou/
  tlou-nx/          this repository
  data/CUSA00557/   your copy of the game: eboot.bin, sce_sys, sce_module, build and the rest. For another disc give its folder in DISC_DATA
  sysroot/          headers of the Switch, step 2
  venv/             Python, step 2
```

The game and its update 1.11 are in one folder, decrypted. `eboot.bin` stays in its SELF wrapper. After step 2,
check that it is the right one and that no file is missing:

```bash
../venv/bin/python tools/docker/game_folder.py files ../data/CUSA00557
```

It says `Your game files are complete.` or what is wrong with them.

Run every command below in the folder of the repository.

### 2. Tools, one time

You need the command line tools of Xcode, [Homebrew](https://brew.sh), [Docker](https://docs.docker.com/desktop/setup/install/mac-install/)
and the [Vulkan SDK](https://vulkan.lunarg.com/sdk/home#mac) in its usual folder, `~/VulkanSDK`. Then:

```bash
brew install ninja cmake ccache lz4 ffmpeg python llvm lld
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

### 3. Pack the game

The archives are packed again so that the console reads them faster, and the movies become smaller. The long sounds
behind the crowded places are decoded beforehand, without any loss. The game goes from about 50 GB to 28.

```bash
tools/pack/pack_game.sh
```

```bash
tools/pack/ready_sounds.sh
```

```bash
tools/pack/movies.sh
```

All can be stopped and started again. The first and the last go on from where they were, the sounds take a minute and begin
anew.

### 4. Translate and compile

The code of the game becomes C in `generated`, then a program for the Switch, not linked yet:

```bash
GENERATE=1 tools/mac/build.sh switch
```

Large textures are read smaller, or the memory of the console is not enough. This makes the list of what to change:

```bash
../venv/bin/python games/tlou/scripts/smaller_textures.py
```

### 5. Shaders

The longest step. Every shader of the game is found in its files and compiled for the GPU of the Switch, about 145 thousand
variants. Making the whole set took us over an hour on five cores, a change of a few shaders takes minutes.

```bash
tools/shaders/pack.sh
```

`not checked against the states met in the game` at the end is not an error. It is about records from our own runs.

### 6. The program

```bash
tools/switch/link.sh
```

The result is `out/switch/tlou-nx.nro`.

### By a profile

The usual build of the Switch takes two things from LLVM 23. The compiler knows from `games/<GAME>/config/game.proftext` how often
every part of the game and of the port ran on a console, and keeps what runs often together. The linker then joins the code of the
game into one piece (LTO). The profile holds names of functions and numbers, no code and no text of the game.

`LLVM` names the folder with `clang`, `LLD` the one with `ld.lld`, those of Homebrew are found without it. Other builds are for
comparing. Each has a folder of its own in `out`, and every step of one build takes the same words.

| Words | Folder | What it is |
|---|---|---|
| none, or `WAY=guided LTO=all` | `out/switch` | the usual build: the profile and LTO |
| `WAY=guided LTO=none` | `out/switch-guided` | the profile without LTO, takes less memory to build |
| `WAY=counts` | `out/switch-counts` | counts how often every part of the game and of the port runs, slower |
| `WAY=even` | `out/switch-even` | neither the profile nor LTO, by the same compiler |
| `WAY=plain` | `out/switch-plain` | the same by the compiler that `clang` names |
| `WAY=commands` | `out/switch-commands` | only the threads that read and record commands by the profile |
| `LTO=commands` | `out/switch-guided-lto-commands` | LTO only for these threads |

A build for the Mac has neither unless you ask: `WAY=guided LTO=all tools/mac/build.sh mac` goes to `out/mac-guided-lto-all`.

```sh
WAY=counts tools/mac/build.sh switch && WAY=counts tools/switch/link.sh
```

The build that counts writes to `/switch/tlou-nx/user/counts/session-NNN` once a minute of play, at the HOME menu and at
exit, without the loading screens, and keeps the last three files. `tools/switch/console.sh counts` asks the open game to
write at once and takes the last file of every session, `console.sh counts closed` takes them from a game that is closed.
A file fits only the ELF it was counted with: keep `out/switch-counts/tlou-nx.elf`. A change of the translation or of a
function throws its counts away.

`ORDER_TURN=200 tools/switch/link.sh` starts the functions of `order.txt` from the 201st: the same program at other
addresses. Compare two builds in two such places each, the addresses alone may be worth some percent.

### 7. The icon on the HOME menu

Started from its own icon, the game gets all four cores of the processor. From the homebrew menu it gets three and is slower.

The icon is a small NSP made on your computer. It needs `prod.keys`, the keys of your own console, in `~/.switch/prod.keys`. Only
`header_key` and `key_area_key_application_00` are read from the file, and nothing is stored.

```bash
tools/switch/forwarder.sh
```

### 8. The card

```bash
tools/switch/card.sh
```

It says when something is missing. Then:

1. copy the folder `out/card/switch/tlou-nx` to `/switch` on the card;
2. install `out/card/The Last of Us Remastered.nsp` with an installer of your choice, the console needs signature patches for it;
3. start the game from its icon.

Saves, `tlou-nx.toml` with the settings and `log.txt` are in `/switch/tlou-nx` too.

### 9. After an update of the port

```bash
GENERATE=1 tools/mac/build.sh switch && ../venv/bin/python games/tlou/scripts/smaller_textures.py && tools/shaders/pack.sh && tools/switch/link.sh
```

Copy two files to `/switch/tlou-nx`, always both: `out/switch/tlou-nx.nro`, and `out/shaders/all.bin` under the name
`tlou-nx-shaders.bin`. Saves and settings stay.

If you come from 0.1.0, run `tools/pack/ready_sounds.sh` once and copy `../data/packed/ready-sounds.bin`, about 0.8 GB, to
`/switch/tlou-nx/game`.
