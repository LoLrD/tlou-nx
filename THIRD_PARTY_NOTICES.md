# Third-party notices

| Part | Source | License |
| --- | --- | --- |
| `base/third_party/atrac9` | [LibAtrac9](https://github.com/Thealexbarney/LibAtrac9), Alex Barney, made faster on ARM by [OlympusPort](https://github.com/KaueSantosOFC/OlympusPort), KaueSantosOFC, who gives the folder as MIT too | MIT |
| `base/third_party/atrac9_fast` | the same [LibAtrac9](https://github.com/Thealexbarney/LibAtrac9), Alex Barney, with the changes of OlympusPort; the transform, the reading of codes, the scaling and the output are rewritten here with vector instructions | MIT |
| `base/third_party/minimp3` | [minimp3](https://github.com/lieff/minimp3) | CC0-1.0 |
| `base/third_party/uam` | [uam](https://github.com/devkitPro/uam) by fincs with Mesa inside, a tool on the Mac only; patches from the reNut ports listed in its `PATCHES.md` | zlib; MIT |
| `base/gpu/stretch/easu.frag`, `rcas.frag` | [AMD FidelityFX Super Resolution 1.0](https://github.com/GPUOpen-Effects/FidelityFX-FSR), Advanced Micro Devices, rewritten for the GPU of the Switch in the reNut ports; `LICENSE-FSR` | MIT |
| `base/gpu/stretch/mako.frag` | [MAKO Scaler](https://github.com/eugeniosegala/MAKO), Eugenio Segala and contributors, `spatial_scaling.comp`, rewritten for the GPU of the Switch in the reNut ports | GPL-3.0-or-later |
| `base/third_party/smaa`, `base/gpu/smooth` | [SMAA](https://github.com/iryoku/smaa), Jorge Jimenez, Jose I. Echevarria, Belen Masia, Fernando Navarro and Diego Gutierrez; the edges with three samples and the mask after the reNut ports | MIT |
| `base/gpu/pm4` | after the command processor of [shadPS4](https://github.com/shadps4-emu/shadPS4) | GPL-2.0-or-later |
| `base/runtime/decoder.c`, `base/runtime/saves.c` | after the runtime of [tlou-remastered-pc](https://github.com/ravencaio/tlou-remastered-pc) and shadPS4 | GPL-2.0-or-later |
| `base/third_party/gcn-recompiler` | shader translator of shadPS4 packed as a library by [TLOU-Remastered-Mac](https://github.com/Liawyer/TLOU-Remastered-Mac), with boost, fmt, magic_enum, sirit and SPIRV-Headers inside | GPL-2.0-or-later; BSL-1.0, MIT, BSD-3-Clause |
| `tools/switch/maxwell.txt` | names of GPU registers from [deko3d](https://github.com/devkitPro/deko3d) 0.5.0 by fincs | zlib |
| `base/third_party/lz4` | [LZ4](https://github.com/lz4/lz4), files of `lib`, Yann Collet | BSD-2-Clause |
| `base/third_party/stb_truetype` | [stb_truetype](https://github.com/nothings/stb) 1.26 by Sean Barrett, with the compiler warning fixes of [Dear ImGui](https://github.com/ocornut/imgui); its notice is at the end of the file | MIT or public domain |
| `base/third_party/kenney` | the Nintendo Switch font of [Input Prompts](https://kenney.nl/assets/input-prompts) 1.5A by [Kenney](https://www.kenney.nl), the buttons in the hints of the game | CC0-1.0 |
| `base/third_party/roboto` | [Roboto](https://github.com/googlefonts/roboto) Medium, Google, the font of the settings menu | Apache-2.0 |
| `tools/switch/build_forwarder.py`, `tools/switch/forwarder.sh` | from the lotrc-nx port, which follows the reNut ports; the loader is [nx-hbloader](https://github.com/switchbrew/nx-hbloader), built from its source | GPL-3.0; ISC |
