#include "areas.h"
#include "stand.h"

#include <dirent.h>
#include <dlfcn.h>
#include <map>
#include <set>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <sys/mman.h>
#include <time.h>

extern "C" {
_Noreturn void stop(const char *format, ...);
bool guest_mapping(u64 at, u64 *start, u64 *end);
bool host_pool_map(HostPool *pool, void *at, uint64_t offset, uint64_t size);
u64 guest_mappings_version(void);
void stand_print(void);
struct dirent *stand_readdir(DIR *folder);
Result __wrap_nvGpuChannelGetErrorNotification(NvGpuChannel *channel, NvNotification *out);
#define SEEN(name, ...) \
    Result __real_##name(__VA_ARGS__); \
    __attribute__((weak_import)) Result __wrap_##name(__VA_ARGS__);
SEEN(nvMapCreate, NvMap *map, void *cpu, u32 size, u32 align, NvKind kind, bool cached)
SEEN(nvAddressSpaceMap, NvAddressSpace *space, u32 handle, bool cached, NvKind kind, iova_t *gpu)
SEEN(nvAddressSpaceMapFixed, NvAddressSpace *space, u32 handle, bool cached, NvKind kind, iova_t gpu)
SEEN(nvAddressSpaceUnmap, NvAddressSpace *space, iova_t gpu)
SEEN(nvGpuChannelAppendEntry, NvGpuChannel *channel, iova_t at, size_t count, u32 flags, u32 threshold)
#undef SEEN
}

namespace {

constexpr u64 FIRST_GPU = 0x400000000, BIG_PAGE = 0x10000, SPACE = 6ull << 30, WINDOW_LEAST = 1ull << 32;

struct Kept {
    u64 size;
    u32 kind;
};

struct Backing {
    u8 *cpu;
    u64 size;
};

std::mutex guard, told_guard;
std::map<u64, Mapping> mappings;
std::map<u64, u64> taken;
std::map<u64, Kept> kept;
std::vector<Backing> backings(1);
std::map<std::string, u64> told;
u64 window_from, window_to, trouble_count, kind_page = BIG_PAGE;

u64 room_take(u64 size) {
    size = (size + BIG_PAGE - 1) & ~(BIG_PAGE - 1);
    u64 at = FIRST_GPU;
    for (const auto &[start, length] : taken) {
        if (start >= at + size) break;
        at = start + length;
    }
    taken[at] = size;
    return at;
}

}

u64 frames_shown;

u64 knob(const char *name, u64 usual) {
    const char *text = getenv(name);
    return text ? strtoull(text, nullptr, 0) : usual;
}

void trouble(const char *kind, const char *format, ...) {
    char text[600];
    va_list list;
    va_start(list, format);
    vsnprintf(text, sizeof text, format, list);
    va_end(list);
    std::string key;
    for (const char *at = text; *at; ++at)
        if (*at < '0' || *at > '9') key += *at;
    std::lock_guard hold(told_guard);
    ++trouble_count;
    if (++told[key] <= 3) say("STAND TROUBLE %s: %s", kind, text);
}

u64 troubles(void) {
    std::lock_guard hold(told_guard);
    return trouble_count;
}

bool mapping_of(u64 at, Mapping *out) {
    std::lock_guard hold(guard);
    auto next = mappings.upper_bound(at);
    if (next == mappings.begin()) return false;
    const Mapping &one = std::prev(next)->second;
    *out = one;
    return at - one.gpu < one.size;
}

u8 *cpu_of(u64 at, u64 size) {
    Mapping one;
    if (!mapping_of(at, &one)) return nullptr;
    if (at - one.gpu + size <= one.size) return one.cpu + (at - one.gpu);
    bool game = reserved(at);
    for (u64 reached = one.gpu + one.size; game && reached < at + size; reached = one.gpu + one.size)
        if (!mapping_of(reached, &one)) return nullptr;
    return game ? cpu_of(at, 1) : nullptr;
}

u64 address_of(u32 subchannel, u32 first) { return (u64)(registers[subchannel][first] & 0xFF) << 32 | registers[subchannel][first + 1]; }

bool reserved(u64 at) { return at >= window_from && at < window_to; }

u32 kind_of(u64 at) {
    Mapping one;
    if (!mapping_of(at, &one)) return 0;
    std::lock_guard hold(guard);
    auto next = kept.upper_bound(at);
    if (next == kept.begin() || at - std::prev(next)->first >= std::prev(next)->second.size) return one.kind;
    return std::prev(next)->second.kind;
}

const char *place_name(u64 at) {
    Mapping one;
    if (reserved(at)) return "game memory";
    return mapping_of(at, &one) ? "memory of the renderer" : "nobody's memory";
}

extern "C" {

Result nvInitialize(void) { return 0; }
Result nvGpuInit(void) { return 0; }
Result nvFenceInit(void) { return 0; }
Result nvMapInit(void) { return 0; }
void nvExit(void) {}
void nvGpuExit(void) {}
void nvFenceExit(void) {}
void nvMapExit(void) {}

const nvioctl_gpu_characteristics *nvGpuGetCharacteristics(void) {
    static nvioctl_gpu_characteristics chip;
    chip.num_gpc = 1, chip.num_tpc_per_gpc = 2, chip.sm_arch_warp_count = 128, chip.big_page_size = 0x20000;
    return &chip;
}
const nvioctl_zcull_info *nvGpuGetZcullInfo(void) {
    static const nvioctl_zcull_info info = {32, 32, 1024, 2048, 32, 32, 192, 32, 64, 16};
    return &info;
}
u32 nvGpuGetZcullCtxSize(void) { return 0x10000; }
Result nvGpuGetTimestamp(u64 *time) { return *time = host_now() * 384 / 625, 0; }

Result __real_nvMapCreate(NvMap *map, void *cpu, u32 size, u32 align, NvKind kind, bool cached) {
    std::lock_guard hold(guard);
    *map = {};
    map->handle = (u32)backings.size(), map->id = ~0u, map->size = size, map->cpu_addr = cpu, map->kind = kind, map->has_init = true, map->is_cpu_cacheable = cached;
    backings.push_back({(u8 *)cpu, size});
    return 0;
}
Result nvMapCreate(NvMap *map, void *cpu, u32 size, u32 align, NvKind kind, bool cached) { return (__wrap_nvMapCreate ? __wrap_nvMapCreate : __real_nvMapCreate)(map, cpu, size, align, kind, cached); }
void nvMapClose(NvMap *map) { map->has_init = false; }

Result nvAddressSpaceCreate(NvAddressSpace *space, u32 page) { return kind_page = page, space->has_init = true, 0; }
void nvAddressSpaceClose(NvAddressSpace *space) {}
Result nvAddressSpaceAlloc(NvAddressSpace *space, bool sparse, u64 size, iova_t *gpu) {
    std::lock_guard hold(guard);
    *gpu = room_take(size);
    if (sparse && size > WINDOW_LEAST) window_from = *gpu, window_to = *gpu + size;
    return 0;
}
Result nvAddressSpaceFree(NvAddressSpace *space, iova_t gpu, u64 size) {
    std::lock_guard hold(guard);
    taken.erase(gpu);
    return 0;
}
Result nvAddressSpaceModify(NvAddressSpace *space, iova_t gpu, u64 offset, u64 size, NvKind kind) {
    u64 at = gpu + offset;
    if (!size || (offset | size) % kind_page || !cpu_of(at, size)) trouble("kind", "%llu bytes at %#llx get kind %#x: they must be whole pages of %llu bytes inside one block", size, at, (u32)kind, kind_page);
    std::lock_guard hold(guard);
    for (auto one = kept.lower_bound(at); one != kept.end() && one->first < at + size;) one = kept.erase(one);
    auto next = kept.lower_bound(at);
    if (next != kept.begin() && std::prev(next)->first + std::prev(next)->second.size > at) std::prev(next)->second.size = at - std::prev(next)->first;
    kept[at] = {size, (u32)kind};
    return 0;
}

Result __real_nvAddressSpaceMapFixed(NvAddressSpace *space, u32 handle, bool cached, NvKind kind, iova_t gpu) {
    std::lock_guard hold(guard);
    mappings[gpu] = {gpu, backings[handle].cpu, backings[handle].size, cached, true, (u32)kind};
    return 0;
}
Result nvAddressSpaceMapFixed(NvAddressSpace *space, u32 handle, bool cached, NvKind kind, iova_t gpu) {
    return (__wrap_nvAddressSpaceMapFixed ? __wrap_nvAddressSpaceMapFixed : __real_nvAddressSpaceMapFixed)(space, handle, cached, kind, gpu);
}
Result __real_nvAddressSpaceMap(NvAddressSpace *space, u32 handle, bool cached, NvKind kind, iova_t *gpu) {
    std::lock_guard hold(guard);
    *gpu = room_take(backings[handle].size);
    mappings[*gpu] = {*gpu, backings[handle].cpu, backings[handle].size, cached, false, (u32)kind};
    return 0;
}
Result nvAddressSpaceMap(NvAddressSpace *space, u32 handle, bool cached, NvKind kind, iova_t *gpu) { return (__wrap_nvAddressSpaceMap ? __wrap_nvAddressSpaceMap : __real_nvAddressSpaceMap)(space, handle, cached, kind, gpu); }
Result __real_nvAddressSpaceUnmap(NvAddressSpace *space, iova_t gpu) {
    std::lock_guard hold(guard);
    auto one = mappings.find(gpu);
    if (one == mappings.end()) return trouble("address", "memory at %#llx is taken from the GPU, but it was never given", gpu), 0;
    if (!one->second.fixed) taken.erase(gpu);
    mappings.erase(one);
    return 0;
}
Result nvAddressSpaceUnmap(NvAddressSpace *space, iova_t gpu) { return (__wrap_nvAddressSpaceUnmap ? __wrap_nvAddressSpaceUnmap : __real_nvAddressSpaceUnmap)(space, gpu); }

Result nvFenceWait(NvFence *fence, s32 timeout) { return host_sleep(200000), 0; }
Result nvMultiFenceWait(NvMultiFence *fence, s32 timeout) { return 0; }

Result nvGpuChannelCreate(NvGpuChannel *channel, NvAddressSpace *space, NvChannelPriority priority) { return memset(channel, 0, sizeof *channel), 0; }
void nvGpuChannelClose(NvGpuChannel *channel) {}
Result nvGpuChannelZcullBind(NvGpuChannel *channel, iova_t at) { return 0; }
Result nvGpuChannelKickoff(NvGpuChannel *channel) {
    u32 notice;
    if (channel_stopped(&notice)) return 1;
    channel->num_entries = 0, channel->fence_incr = 0;
    return 0;
}
Result __real_nvGpuChannelAppendEntry(NvGpuChannel *channel, iova_t at, size_t count, u32 flags, u32 threshold) {
    u32 notice;
    if (channel_stopped(&notice)) return 1;
    channel->num_entries = channel->num_entries % (GPFIFO_QUEUE_SIZE - 1) + 1;
    piece_send(at, (u32)count, flags);
    return 0;
}
Result nvGpuChannelAppendEntry(NvGpuChannel *channel, iova_t at, size_t count, u32 flags, u32 threshold) {
    return (__wrap_nvGpuChannelAppendEntry ? __wrap_nvGpuChannelAppendEntry : __real_nvGpuChannelAppendEntry)(channel, at, count, flags, threshold);
}
extern "C" Result __real_nvioctlChannel_AllocGpfifoEx2(u32 fd, u32 entries, u32 flags, u32 first, u32 second, u32 third, u32 fourth, nvioctl_fence *fence) { return 0; }
extern "C" Result __real_nvioctlChannel_KickoffPb(u32 fd, nvioctl_gpfifo_entry *entries, u32 count, u32 flags, nvioctl_fence *fence) { return 0; }
Result __real_nvGpuChannelGetErrorNotification(NvGpuChannel *channel, NvNotification *out) {
    u32 notice;
    if (!channel_stopped(&notice)) return 1;
    *out = {host_now(), notice, 0, 0xFFFF};
    return 0;
}
Result nvGpuChannelGetErrorNotification(NvGpuChannel *channel, NvNotification *out) { return __wrap_nvGpuChannelGetErrorNotification(channel, out); }
Result nvGpuChannelGetErrorInfo(NvGpuChannel *channel, NvError *out) { return 1; }

void armDCacheFlush(void *at, size_t size) {}
void armDCacheClean(void *at, size_t size) {}
void mutexLock(Mutex *mutex) {
    while (__atomic_exchange_n(mutex, 1, __ATOMIC_ACQUIRE)) host_yield();
}
void mutexUnlock(Mutex *mutex) { __atomic_store_n(mutex, 0, __ATOMIC_RELEASE); }
void svcSleepThread(s64 ns) { host_sleep((u64)ns); }
Result svcQueryMemory(MemoryInfo *about, u32 *page, u64 at) {
    static const u64 some[2] = {1, 2};
    about->addr = (u64)some, about->size = sizeof some;
    return 0;
}
void stand_over(const void *from, long over) {
    Dl_info about = {};
    dladdr(from, &about);
    trouble("lists", "%s wrote %ld words more than it made room for", about.dli_sname ?: "deko3d", over);
}
void stand_code_start(void) __asm__("__start");
void stand_code_start(void) {}

NWindow *nwindowGetDefault(void) {
    static NWindow window;
    return &window;
}
Result nwindowConfigureBuffer(NWindow *window, s32 slot, NvGraphicBuffer *buffer) { return 0; }
Result nwindowDequeueBuffer(NWindow *window, s32 *slot, NvMultiFence *fence) {
    static s32 turn;
    if (fence) fence->num_fences = 0;
    *slot = turn++ % 3;
    return 0;
}
Result nwindowQueueBuffer(NWindow *window, s32 slot, const NvMultiFence *fence) { return host_sleep(16000000), 0; }
Result nwindowReleaseBuffers(NWindow *window) { return 0; }
Result nwindowSetCrop(NWindow *window, s32 left, s32 top, s32 right, s32 bottom) { return 0; }
Result nwindowSetDimensions(NWindow *window, u32 width, u32 height) { return 0; }
Result nwindowSetSwapInterval(NWindow *window, u32 interval) { return 0; }
Result nwindowSetTransform(NWindow *window, u32 transform) { return 0; }

void switch_monitor_frame(uint32_t width, uint32_t height) {
    static const u64 every = knob("STAND_PRINT_EVERY", 50);
    if (++frames_shown % every == 0) stand_print();
}

static const char *in_folder(const char *name) {
    static char paths[4][1024];
    static u32 turn;
    char *path = paths[turn++ % 4];
    snprintf(path, sizeof paths[0], "%s/%s", getenv("STAND_FOLDER") ?: "out/stand", name);
    return path;
}
const char *switch_shader_file(void) { return getenv("STAND_SHADERS") ?: "out/shaders/shaders.bin"; }
const char *switch_trace_file(void) { return in_folder("gpu-stop.txt"); }
const char *switch_library_file(void) { return getenv("SHADER_LIBRARY") ?: "none"; }
const char *switch_record_file(bool before) { return in_folder(before ? "gpu-stop-before.bin" : "gpu-stop.bin"); }
bool host_pool_map(HostPool *pool, void *at, uint64_t offset, uint64_t size) {
    static Areas areas;
    static bool given[SPACE / SWITCH_CHUNK];
    u64 base = host_game_space(), start = (u64)at;
    if (start - base >= SPACE || start + size > base + SPACE || !areas_add(&areas, start, start + size)) return false;
    for (u64 slot = (start - base) / SWITCH_CHUNK; slot <= (start + size - 1 - base) / SWITCH_CHUNK; ++slot) {
        if (given[slot]) continue;
        given[slot] = mmap((void *)(base + slot * SWITCH_CHUNK), SWITCH_CHUNK, PROT_READ | PROT_WRITE, MAP_FIXED | MAP_ANON | MAP_PRIVATE, -1, 0) != MAP_FAILED;
        if (!given[slot]) return false;
    }
    return true;
}
SwitchSpace switch_game_space(void) { return {host_game_space(), SPACE}; }
bool switch_memory_committed(uint64_t at) {
    u64 start, end;
    return guest_mapping(at, &start, &end);
}
bool switch_memory_commit(uint64_t at) { return switch_memory_committed(at); }
uint32_t switch_memory_changes(void) { return (u32)guest_mappings_version(); }
bool switch_memory_spare(uint64_t size) { return true; }
}

struct dirent *stand_readdir(DIR *folder) {
    struct dirent *entry = readdir(folder);
    while (entry && (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."))) entry = readdir(folder);
    if (entry) entry->d_ino = 0;
    return entry;
}
