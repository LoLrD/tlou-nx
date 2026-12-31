#pragma once

#include "runtime.h"
#include "worked.h"

#include <stdio.h>

typedef struct Watched {
    u64 began;
    Setting key;
    struct Watched **top, *outer;
} Watched;

void stopwatch_start(void);
void stopwatch_stop(void);
void stopwatch_begin(void);
void stopwatch_end(void);
void stopwatch_write(FILE *file, u32 frames);
void watch_open(Watched *one, Setting key, Watched **top);
void watch_close(Watched *one);
Watched **watch_top(Thread *c);

#if WITH_MEASURE
static inline void watch_begin(Watched *one, Setting key, Thread *c) {
    if (__atomic_load_n(&keys_watched, __ATOMIC_RELAXED)) watch_open(one, key, watch_top(c));
}

static inline void watch_begin_alone(Watched *one, Setting key, Watched **top) {
    if (__atomic_load_n(&keys_watched, __ATOMIC_RELAXED)) watch_open(one, key, top);
}

static inline void watch_end(Watched *one) {
    if (one->top) watch_close(one);
}

#define WATCH(key) \
    Watched watched __attribute__((cleanup(watch_end))) = {0}; \
    watch_begin(&watched, key, c)

#define WATCH_ALONE(key) \
    Watched *outer = NULL, watched __attribute__((cleanup(watch_end))) = {0}; \
    watch_begin_alone(&watched, key, &outer)
#else
#define WATCH(key)
#define WATCH_ALONE(key)
#endif
