#include "system.h"

#include <deko3d.h>
#include <switch.h>

enum { BIG_PAGE = 0x10000 };

_Static_assert(sizeof(NvMap) <= sizeof(SystemMap), "SystemMap is too small");

static NvAddressSpace *address_space(void *device) { return (NvAddressSpace *)((char *)device + sizeof(DkDeviceMaker)); }

uint32_t system_window_reserve(void *device, uint64_t size, uint64_t *gpu) { return nvAddressSpaceAlloc(address_space(device), true, size, gpu); }

uint32_t system_chunk_map(void *device, SystemMap *map, void *cpu, uint32_t size, uint64_t gpu) {
    Result result = nvMapCreate((NvMap *)map, cpu, size, BIG_PAGE, NvKind_Pitch, true);
    if (R_FAILED(result)) return result;
    return nvAddressSpaceMapFixed(address_space(device), nvMapGetHandle((NvMap *)map), true, NvKind_Pitch, gpu);
}

void system_cache_flush(const void *at, uint64_t size) { armDCacheFlush((void *)at, size); }
void system_cache_clean(const void *at, uint64_t size) { armDCacheClean((void *)at, size); }

void *system_window(void) { return nwindowGetDefault(); }
