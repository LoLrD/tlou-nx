#include "stopwatch.h"
#include "awake.h"

#include <stdlib.h>
#include <string.h>

enum { BANKS = 64 };

typedef struct {
    u64 ticks, calls, worked;
} Count;

typedef Count Bank[SETTING_COUNT];

bool keys_watched;

static Bank *banks;
static Bank first, found;

static u64 clock_now(void) {
    u64 value;
#if HOST_MAC
    __asm__ volatile("mrs %0, cntvct_el0" : "=r"(value));
#else
    __asm__ volatile("mrs %0, cntpct_el0" : "=r"(value));
#endif
    return value;
}

static Count *count_of(Setting key) {
    const GuestThread *thread = thread_current();
    return &banks[thread ? thread->id % BANKS : 0][key];
}

static void add(u64 *to, u64 more) { __atomic_store_n(to, __atomic_load_n(to, __ATOMIC_RELAXED) + more, __ATOMIC_RELAXED); }

void watch_open(Watched *one, Setting key, Watched **top) {
    for (const Watched *outer = *top; outer; outer = outer->outer)
        if (outer->key == key) return;
    *one = (Watched){.key = key, .top = top, .outer = *top};
    *top = one;
    one->began = clock_now();
}

void watch_close(Watched *one) {
    u64 spent = clock_now() - one->began;
    Count *count = count_of(one->key);
    *one->top = one->outer;
    add(&count->ticks, spent);
    add(&count->calls, 1);
}

void watch_worked(Setting key) { add(&count_of(key)->worked, 1); }

void stopwatch_start(void) {
    if (!banks) banks = calloc(BANKS, sizeof *banks);
    __atomic_store_n(&keys_watched, true, __ATOMIC_RELEASE);
}

void stopwatch_stop(void) { __atomic_store_n(&keys_watched, false, __ATOMIC_RELEASE); }

static Count count_now(Setting key) {
    Count sum = {0};
    for (u32 k = 0; k < BANKS; ++k) {
        const Count *one = &banks[k][key];
        sum.ticks += __atomic_load_n(&one->ticks, __ATOMIC_RELAXED);
        sum.calls += __atomic_load_n(&one->calls, __ATOMIC_RELAXED);
        sum.worked += __atomic_load_n(&one->worked, __ATOMIC_RELAXED);
    }
    return sum;
}

void stopwatch_begin(void) {
    for (Setting key = 0; key < SETTING_COUNT; ++key) first[key] = count_now(key);
}

void stopwatch_end(void) {
    for (Setting key = 0; key < SETTING_COUNT; ++key) {
        Count now = count_now(key);
        found[key] = (Count){now.ticks - first[key].ticks, now.calls - first[key].calls, now.worked - first[key].worked};
    }
}

void stopwatch_write(FILE *file, u32 frames) {
    for (Setting key = 0; key < SETTING_COUNT; ++key) {
        const Count *one = &found[key];
        if (one->calls || one->worked) fprintf(file, " %s=%.4f/%.2f/%.2f", setting_name(key), (double)one->ticks * 1000 / (double)awake_second() / frames, (double)one->calls / frames, (double)one->worked / frames);
    }
}
