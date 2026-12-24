#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t storage[8];
} SystemMap;

uint32_t system_window_reserve(void *device, uint64_t size, uint64_t *gpu);
uint32_t system_chunk_map(void *device, SystemMap *map, void *cpu, uint32_t size, uint64_t gpu);
void system_cache_flush(const void *at, uint64_t size);
void system_cache_clean(const void *at, uint64_t size);
void *system_window(void);

#ifdef __cplusplus
}
#endif
