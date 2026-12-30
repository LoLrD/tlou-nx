#include "awake.h"

#include <stdbool.h>

#if HOST_MAC
#define COUNTER "cntvct_el0"
#else
#define COUNTER "cntpct_el0"
#endif

enum { GAP_MOST = 4, STEP_LEAST = 64, CACHE_LINE = 64 };

static struct {
    _Alignas(CACHE_LINE) uint64_t asleep;
    uint64_t last;
} ticks;

static uint64_t counter(void) {
    uint64_t value;
    __asm__ volatile("isb\n\tmrs %0, " COUNTER : "=r"(value));
    return value;
}

uint64_t awake_second(void) {
    static uint64_t second;
    uint64_t value = __atomic_load_n(&second, __ATOMIC_RELAXED);
    if (value) return value;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(value));
    __atomic_store_n(&second, value, __ATOMIC_RELAXED);
    return value;
}

static uint64_t last_move(uint64_t from, uint64_t to) {
    __atomic_compare_exchange_n(&ticks.last, &from, to, false, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED);
    return to;
}

uint64_t awake_ticks(void) {
    int64_t second = (int64_t)awake_second(), most = second / GAP_MOST;
    for (;;) {
        uint64_t gone = __atomic_load_n(&ticks.asleep, __ATOMIC_ACQUIRE), now = counter() - gone, before = __atomic_load_n(&ticks.last, __ATOMIC_ACQUIRE);
        int64_t gap = (int64_t)(now - before);
        if (before && gap > most) {
            if (__atomic_compare_exchange_n(&ticks.asleep, &gone, gone + (uint64_t)(gap - most), false, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) return last_move(before, before + (uint64_t)most);
            continue;
        }
        if (__atomic_load_n(&ticks.asleep, __ATOMIC_RELAXED) == gone) return gap > second / STEP_LEAST ? last_move(before, now) : now;
    }
}
