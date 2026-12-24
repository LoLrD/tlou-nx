#include "system.h"

#include <deko3d.h>
#include <stdio.h>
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

static NvNotification notice;
static NvError problem;
static bool problem_known;
static Result problem_result;

Result __real_nvGpuChannelGetErrorNotification(NvGpuChannel *channel, NvNotification *out);
Result __wrap_nvGpuChannelGetErrorNotification(NvGpuChannel *channel, NvNotification *out) {
    Result result = __real_nvGpuChannelGetErrorNotification(channel, out);
    if (R_FAILED(result) || !out->status || problem_known) return result;
    notice = *out;
    for (u32 k = 0; k < 20; ++k) {
        problem_result = nvGpuChannelGetErrorInfo(channel, &problem);
        if (R_SUCCEEDED(problem_result) && problem.type) break;
        svcSleepThread(5000000);
    }
    __atomic_store_n(&problem_known, true, __ATOMIC_RELEASE);
    return result;
}

bool system_gpu_problem(char *text, size_t size) {
    static const char *const names[] = {"no details", "page fault", "wrong command", "command list refused", "timeout"};
    if (!__atomic_load_n(&problem_known, __ATOMIC_ACQUIRE)) return false;
    const u32 *more = problem.info;
    int length = snprintf(text, size, "%s, notice %u %u, details %#x", R_SUCCEEDED(problem_result) && problem.type < sizeof names / sizeof *names ? names[problem.type] : "unknown", notice.info32, notice.info16, problem_result);
    if (R_SUCCEEDED(problem_result) && problem.type == 1) snprintf(text + length, size - (size_t)length, ", %s at %#x%08x, info %#x", more[3] == 2 ? "write" : "read", more[1], more[2], more[0]);
    else snprintf(text + length, size - (size_t)length, ", type %u: %#x %#x %#x %#x %#x", problem.type, more[0], more[1], more[2], more[3], more[4]);
    return true;
}
