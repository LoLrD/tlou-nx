#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SETTINGS(X) \
    X(GAME_DATA, "", "folder with the game's files, its usual place when empty") \
    X(GAME_USER, "", "folder for saves and caches, its usual place when empty") \
    X(GAME_LANGUAGE, "auto", "PS4 number of the system language: 1 English, 8 Russian; auto takes the one of the console") \
    X(FRAME_LIMIT, "60", "frames a second, for games whose patches can change it") \
    X(DIRECT_MB, "4608", "direct memory the game sees") \
    X(FLEXIBLE_MB, "448", "flexible memory the game sees") \
    X(MAIN_STACK_KB, "2048", "stack of the game's main thread") \
    X(CORES, "0", "Switch: cores for the game, 0 takes every core the process has") \
    X(RENDER, "1", "0 runs without a picture") \
    X(RENDER_THREADS, "2", "Switch: 1 records GPU commands on the thread that decodes them") \
    X(SKIP_LEVEL_FROM, "512", "Switch: compressed textures of this size and larger lose their top level, 0 keeps it") \
    X(HEARTBEAT_SECONDS, "5", "seconds between reports on memory and threads") \
    X(PRINT_EVERY, "300", "Switch: frames between reports on the renderer") \
    X(FAST_COMPUTE, "1", "Switch: 0 reads the buffers of compute shaders one word at a time and keeps their groups whole") \
    X(GPU_WATCH, "240", "Switch: frames between timings of every shader, 0 never") \
    X(PROFILE_SECONDS, "0", "Switch: length of one part of the function profile, 0 is off") \
    X(INPUT, "", "script of buttons, see games/*/scenarios") \
    X(SOUND_FILE, "", "Mac: file for the sound of the main port") \
    X(SHOT_FOLDER, "", "Mac: folder for pictures, set by tools/mac/run_guard.py") \
    X(SHOT_EVERY, "0", "Mac: save every so many frames as a picture") \
    X(WATCH_SECOND, "0", "Mac: describe and save every pass of the frame at this second") \
    X(WATCH_SCENE, "0", "Mac: 1 does the same for the first frames of a scene") \
    X(EXPORT_SHADERS, "0", "Mac: 1 writes every shader for tools/shaders/pack.cpp") \
    X(DUMP_SHADERS, "0", "Mac: 1 writes the Metal text of every shader") \
    X(SKIP_SHADER, "0", "Mac: hash of a shader to leave out") \
    X(CHECK_CHOICE, "0", "Mac: 1 compares the fast choice of a shader variant with the full search") \
    X(CHECK_READS, "0", "Mac: 1 compares every constant read beside unfinished GPU writes with the memory after a full wait") \
    X(ALWAYS_WAIT, "0", "Mac: 1 waits before every dispatch") \
    X(STOP_ON_INT, "1", "0 goes on after a failed check of the game") \
    X(TRACE_FILES, "0", "1 prints every file the game opens") \
    X(TRACE_MEMORY, "0", "1 prints every memory request of the game") \
    X(TRACE_IMAGES, "0", "Mac: 1 prints every image the renderer makes") \
    X(TRACE_WRITE, "0", "Mac: address whose writes by the GPU are printed") \
    X(TRACE_WRITE_SIZE, "0x1000000", "Mac: size of the area TRACE_WRITE looks at")

typedef enum {
#define X(name, value, about) SET_##name,
    SETTINGS(X)
#undef X
    SETTING_COUNT
} Setting;

typedef struct {
    Setting setting;
    const char *value;
} GameSetting;

extern const GameSetting game_settings[];
extern const uint32_t game_setting_count;

uint64_t option(Setting setting);
const char *option_text(Setting setting);

#ifdef __cplusplus
}
#endif
