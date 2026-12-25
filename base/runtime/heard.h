#pragma once

#include "runtime.h"

enum { HEARD_FRAMES = 8 };

typedef struct Heard {
    struct Heard *next, *newer, *older;
    u64 print;
    u32 size, sound_size, users, config, used[HEARD_FRAMES];
    bool fresh;
    u8 data[];
} Heard;

typedef struct {
    const u8 *before, *now;
    u32 size, config;
} HeardKey;

static inline i16 *heard_sound(Heard *heard) { return (i16 *)(heard->data + 2 * (u64)heard->size); }

Heard *heard_find(const HeardKey *key);
Heard *heard_new(const HeardKey *key, u32 sound_size);
void heard_keep(Heard *heard);
void heard_leave(Heard *heard);
void heard_print(void);
