#include "runtime.h"

#include <stdio.h>
#include <string.h>

#define CHUNK_LIST "build/ps4/main/chunks.txt"
#define SPEECH_FILE "/app0/build/ps4/main/sound1/streams/speech/%s.psarc"

enum { CHUNKS = 256, NAME = 32, LINE = 256 };

static bool missing[CHUNKS];

static bool is_speech(const char *name) {
    size_t size = strlen(name);
    return size > 3 && (!strcmp(name + size - 3, "-sp") || !strcmp(name + size - 3, "-mp"));
}

static bool speech_here(const char *name) {
    char path[1024];
    snprintf(path, sizeof path, SPEECH_FILE, name);
    return guest_file_here(path);
}

static void chunks_read(void) {
    char path[1024], line[LINE], name[NAME];
    u32 number;
    snprintf(path, sizeof path, "%s/%s", host_data_folder(), CHUNK_LIST);
    FILE *list = fopen(path, "r");
    if (!list) return say("%s was not read", path);
    while (fgets(line, sizeof line, list))
        if (sscanf(line, "%31s %u", name, &number) == 2 && number < CHUNKS && is_speech(name)) missing[number] = !speech_here(name);
    fclose(list);
}

bool game_chunk_here(u32 chunk) {
    static u32 once;
    static bool known;
    lock_take(&once);
    if (!known) chunks_read(), known = true;
    lock_give(&once);
    return chunk >= CHUNKS || !missing[chunk];
}
