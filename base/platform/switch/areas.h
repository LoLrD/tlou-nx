#pragma once

#include <stdbool.h>
#include <stdint.h>

enum { AREAS = 64 };

typedef struct {
    uint64_t start, end;
} Area;

typedef struct {
    Area items[AREAS];
    uint32_t count;
} Areas;

static inline bool areas_add(Areas *areas, uint64_t start, uint64_t end) {
    for (Area *area = areas->items; area < areas->items + areas->count; ++area) {
        if (start < area->start || start > area->end) continue;
        if (end > area->end) __atomic_store_n(&area->end, end, __ATOMIC_RELEASE);
        return true;
    }
    if (areas->count == AREAS) return false;
    areas->items[areas->count] = (Area){start, end};
    __atomic_add_fetch(&areas->count, 1, __ATOMIC_RELEASE);
    return true;
}
