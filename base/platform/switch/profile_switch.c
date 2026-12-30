#include "frames.h"
#include "memory_switch.h"

#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include <switch.h>

#define FOLDER "sdmc:/switch/" GAME_NAME

enum { THREADS = 96, SAMPLES = 1 << 14, PRIORITY = 0x2B, STACK = 0x8000, BUSY_PERCENT = 1, TRIES = 3, FINISH_TRIES = 100, COST_TURNS = 1000, COST_TRIES = 5, COST_EACH = 8, CORES = 4 };
enum { PLACE = 8 << 20, PLACE_STEP = 4096 + 64, PLACE_TURNS = PLACE / PLACE_STEP, LINE = 64, OUTSIDE = 1 << 20 };

typedef struct {
    uint32_t thread, pc, link, caller;
} Sample;

typedef struct {
    SwitchThread thread;
    uint64_t ticks, spent;
    bool busy;
} Watched;

extern char _start[];

static Thread sampler;
static alignas(0x1000) uint8_t stack[STACK];
static Watched watched[THREADS];
static uint32_t watched_count, samples_count, period, finishing, reports;
static uint64_t reported;
static uint64_t game_ticks, idle_ticks[CORES], own_ticks;
static Sample samples[SAMPLES];

static uint64_t ticks_of(Handle handle) {
    u64 ticks = 0;
    svcGetInfo(&ticks, InfoType_ThreadTickCount, handle, TickCountInfo_Total);
    return ticks;
}

static void threads_refresh(uint64_t passed) {
    static SwitchThread now[THREADS];
    static Watched before[THREADS];
    uint32_t count = switch_threads(now, THREADS), old = watched_count;
    memcpy(before, watched, sizeof before);
    for (uint32_t k = 0; k < count; ++k) {
        watched[k] = (Watched){now[k], ticks_of(now[k].handle), 0, false};
        const Watched *same = NULL;
        for (uint32_t n = 0; n < old && !same; ++n)
            if (before[n].thread.handle == now[k].handle && !strcmp(before[n].thread.name, now[k].name)) same = &before[n];
        uint64_t more = watched[k].ticks - (same ? same->ticks : 0);
        game_ticks += more;
        if (!same) continue;
        watched[k].spent = same->spent + more;
        watched[k].busy = more * 100 > passed * BUSY_PERCENT;
    }
    watched_count = count;
}

static uint32_t place(uint64_t at) { return at - (uint64_t)_start < 0x10000000 ? (uint32_t)(at - (uint64_t)_start) : 0; }

static void sample(void) {
    static uint32_t turn;
    for (uint32_t tries = 0; tries < watched_count; ++tries) {
        const Watched *one = &watched[turn++ % watched_count];
        if (!one->busy) continue;
        if (R_FAILED(svcSetThreadActivity(one->thread.handle, ThreadActivity_Paused))) continue;
        ThreadContext context;
        uint64_t caller = 0;
        if (R_SUCCEEDED(svcGetThreadContext3(&context, one->thread.handle)) && samples_count < SAMPLES) {
            if (context.fp && !(context.fp & 15) && context.fp >= context.sp && host_readable(context.fp)) caller = ((const uint64_t *)context.fp)[1];
            samples[samples_count++] = (Sample){one->thread.handle, place(context.pc.x), place(context.lr), place(caller)};
        }
        svcSetThreadActivity(one->thread.handle, ThreadActivity_Runnable);
        return;
    }
}

static void idle_read(uint64_t *idle) {
    s32 own;
    u64 allowed;
    svcGetThreadCoreMask(&own, &allowed, CUR_THREAD_HANDLE);
    for (uint32_t core = 0; core < CORES; ++core)
        if (R_SUCCEEDED(svcSetThreadCoreMask(CUR_THREAD_HANDLE, (s32)core, 1u << core))) svcGetInfo(&idle[core], InfoType_IdleTickCount, INVALID_HANDLE, TickCountInfo_Total);
    svcSetThreadCoreMask(CUR_THREAD_HANDLE, own, (u32)allowed);
}

static void cores_tell(uint32_t number, uint64_t passed) {
    uint64_t idle[CORES] = {0}, own = ticks_of(CUR_THREAD_HANDLE);
    idle_read(idle);
    char text[256];
    int length = snprintf(text, sizeof text, "cores %u: idle, %%:", number);
    double whole = 0, free = 0, game = (double)game_ticks / (double)passed, profile = (double)(own - own_ticks) / (double)passed;
    for (uint32_t core = 0; core < CORES; ++core) {
        if (!idle[core]) continue;
        double part = (double)(idle[core] - idle_ticks[core]) / (double)passed;
        length += snprintf(text + length, sizeof text - (size_t)length, " %.1f", 100 * part);
        idle_ticks[core] = idle[core];
        free += part;
        ++whole;
    }
    length += snprintf(text + length, sizeof text - (size_t)length, "; of %.0f cores the game held %.2f, the profile %.2f, other programs of the console %.2f\n", whole, game, profile, whole - free - game - profile);
    own_ticks = own;
    game_ticks = 0;
    host_log(text, (size_t)length);
}

static void report(uint64_t passed) {
    char text[160];
    FILE *file = fopen(FOLDER "/profile.bin", reports++ ? "ab" : "wb");
    const uint32_t number = reports;
    if (!file) return;
    for (uint32_t k = 0; k < watched_count; ++k) {
        Watched *one = &watched[k];
        uint32_t share = (uint32_t)(one->spent * 1000 / passed);
        one->spent = 0;
        if (!share) continue;
        host_log(text, (size_t)snprintf(text, sizeof text, "profile %u: %3u.%u %% %s\n", number, share / 10, share % 10, one->thread.name));
        fprintf(file, "T %u %u %u %s\n", number, one->thread.handle, share, one->thread.name);
    }
    cores_tell(number, passed);
    fprintf(file, "S %u %u\n", number, samples_count);
    fwrite(samples, sizeof *samples, samples_count, file);
    fputc('\n', file);
    reported += sizeof *samples * samples_count;
    fclose(file);
    samples_count = 0;
}

#define COST(name, text) \
    static void name(uint64_t *word) { \
        uint64_t at = (uint64_t)word, kept = 0, failed = 0; \
        for (uint32_t k = 0; k < COST_TURNS; ++k) __asm__ volatile(".rept 8\n" text ".endr" : "+r"(at), "+&r"(kept), "+&r"(failed) : "r"(word) : "memory"); \
    }

COST(cost_nothing, "")
COST(cost_read, "ldr %0, [%0]\n")
COST(cost_ordered_read, "ldar %0, [%0]\n")
COST(cost_write, "str %3, [%3]\n")
COST(cost_ordered_write, "stlr %3, [%3]\n")
COST(cost_change, "1: ldxr %1, [%3]\nstxr %w2, %1, [%3]\ncbnz %w2, 1b\n")
COST(cost_ordered_change, "1: ldaxr %1, [%3]\nstlxr %w2, %1, [%3]\ncbnz %w2, 1b\n")
COST(cost_barrier, "dmb ish\n")

static double cost_of(void (*commands)(uint64_t *word)) {
    static alignas(64) uint64_t word;
    word = (uint64_t)&word;
    uint64_t least = UINT64_MAX;
    for (uint32_t k = 0; k < COST_TRIES; ++k) {
        uint64_t began = armGetSystemTick();
        commands(&word);
        uint64_t spent = armGetSystemTick() - began;
        least = spent < least ? spent : least;
    }
    return (double)armTicksToNs(least * 1000) / 1000 / (COST_TURNS * COST_EACH);
}

static void costs_tell(void) {
    char text[256];
    double nothing = cost_of(cost_nothing);
    HostClocks clocks = {0};
    host_clocks(&clocks);
    host_log(text, (size_t)snprintf(text, sizeof text, "commands at %u MHz, ns each: read %.1f, ordered %.1f; write %.1f, ordered %.1f; change %.1f, ordered %.1f; barrier %.1f\n", clocks.processor, cost_of(cost_read) - nothing,
                                    cost_of(cost_ordered_read) - nothing, cost_of(cost_write) - nothing, cost_of(cost_ordered_write) - nothing, cost_of(cost_change) - nothing, cost_of(cost_ordered_change) - nothing, cost_of(cost_barrier) - nothing));
}

#define PAIR(name, text) \
    static void name(uint8_t *place, uint64_t size) { \
        uint64_t words[8] = {0}, kept = 0; \
        for (uint8_t *far = place; far < place + size; far += PLACE_STEP) __asm__ volatile(text : "+&r"(kept) : "r"(far), "r"(words) : "memory"); \
    }

PAIR(read_plain, "ldr %0, [%1]\nldr %0, [%2]\nldr %0, [%2, #8]\n")
PAIR(read_ordered, "ldr %0, [%1]\nldar %0, [%2]\nldr %0, [%2, #8]\n")
PAIR(read_fenced, "ldr %0, [%1]\nldr %0, [%2]\ndmb ishld\nldr %0, [%2, #8]\n")
PAIR(near_plain, "ldr %0, [%2]\nldr %0, [%2, #8]\nldr %0, [%2, #16]\n")
PAIR(near_ordered, "ldr %0, [%2]\nldar %0, [%2]\nldr %0, [%2, #16]\n")
PAIR(near_fenced, "ldr %0, [%2]\nldr %0, [%2]\ndmb ishld\nldr %0, [%2, #16]\n")
PAIR(write_plain, "str %0, [%1]\nstr %0, [%2, #8]\nstr %0, [%2]\n")
PAIR(write_ordered, "str %0, [%1]\nstr %0, [%2, #8]\nstlr %0, [%2]\n")
PAIR(write_fenced, "str %0, [%1]\nstr %0, [%2, #8]\ndmb ish\nstr %0, [%2]\n")
PAIR(put_plain, "str %0, [%2, #8]\nstr %0, [%2, #16]\nstr %0, [%2]\n")
PAIR(put_ordered, "str %0, [%2, #8]\nstr %0, [%2, #16]\nstlr %0, [%2]\n")
PAIR(put_fenced, "str %0, [%2, #8]\nstr %0, [%2, #16]\ndmb ish\nstr %0, [%2]\n")

#define LINES(name, text) \
    static void name(uint8_t *place, uint64_t size) { \
        uint64_t kept = 0; \
        for (uint8_t *line = place; line < place + size; line += LINE) __asm__ volatile(text : "+&r"(kept) : "r"(line) : "v0", "v1", "memory"); \
        __asm__ volatile("dsb sy" : : : "memory"); \
    }

LINES(lines_write_4, ".irp k, 0, 4, 8, 12, 16, 20, 24, 28, 32, 36, 40, 44, 48, 52, 56, 60\nstr %w0, [%1, #\\k]\n.endr\n")
LINES(lines_write_16, "stp q0, q1, [%1]\nstp q0, q1, [%1, #32]\n")
LINES(lines_read_4, ".irp k, 0, 4, 8, 12, 16, 20, 24, 28, 32, 36, 40, 44, 48, 52, 56, 60\nldr %w0, [%1, #\\k]\n.endr\n")
LINES(lines_read_16, "ldp q0, q1, [%1]\nldp q0, q1, [%1, #32]\n")
LINES(lines_clean, "dc cvac, %1\n")

static double place_cost(void (*work)(uint8_t *place, uint64_t size), uint8_t *place, uint64_t size, uint64_t step) {
    uint64_t least = UINT64_MAX;
    for (uint32_t k = 0; k < COST_TRIES; ++k) {
        uint64_t began = armGetSystemTick();
        work(place, size);
        uint64_t spent = armGetSystemTick() - began;
        least = spent < least ? spent : least;
    }
    return (double)armTicksToNs(least * 1000) / 1000 / ((double)size / (double)step);
}

static void pairs_tell(const char *where, uint8_t *place, uint64_t size) {
    static const struct {
        const char *name;
        void (*work[3])(uint8_t *place, uint64_t size);
    } kinds[] = {{"read after a far read", {read_plain, read_ordered, read_fenced}}, {"read after a near one", {near_plain, near_ordered, near_fenced}}, {"write after a far write", {write_plain, write_ordered, write_fenced}}, {"write after near ones", {put_plain, put_ordered, put_fenced}}};
    char text[256];
    for (uint32_t k = 0; k < sizeof kinds / sizeof *kinds; ++k) {
        double cost[3];
        for (uint32_t way = 0; way < 3; ++way) cost[way] = place_cost(kinds[k].work[way], place, size, PLACE_STEP);
        host_log(text, (size_t)snprintf(text, sizeof text, "order, far is %s, ns for a group: %s: plain %.1f, ordered command %.1f, plain with a barrier %.1f\n", where, kinds[k].name, cost[0], cost[1], cost[2]));
    }
}

static void lines_tell(const char *name, uint8_t *place, uint64_t size) {
    char text[256];
    double write4 = place_cost(lines_write_4, place, size, LINE), write16 = place_cost(lines_write_16, place, size, LINE), read4 = place_cost(lines_read_4, place, size, LINE), read16 = place_cost(lines_read_16, place, size, LINE), clean = place_cost(lines_clean, place, size, LINE);
    host_log(text, (size_t)snprintf(text, sizeof text, "memory %s, ns for 64 bytes: write by 4 bytes %.1f, by 16 %.1f; read by 4 %.1f, by 16 %.1f; write the cache back %.1f\n", name, write4, write16, read4, read16, clean));
}

static void places_tell(void) {
    uint8_t *place = memalign(SWITCH_CHUNK, PLACE);
    if (!place) return;
    memset(place, 0, PLACE);
    pairs_tell("in the cache", place, PLACE);
    lines_tell("in the cache, colder than it holds", place, PLACE);
    armDCacheFlush(place, OUTSIDE);
    if (R_SUCCEEDED(svcSetMemoryAttribute(place, OUTSIDE, MemAttr_IsUncached, MemAttr_IsUncached))) {
        pairs_tell("out of the cache", place, OUTSIDE);
        lines_tell("out of the cache", place, OUTSIDE);
        svcSetMemoryAttribute(place, OUTSIDE, MemAttr_IsUncached, 0);
    }
    free(place);
}

static void run(void *unused) {
    costs_tell();
    places_tell();
    const uint64_t frequency = armGetSystemTickFreq();
    idle_read(idle_ticks);
    uint64_t second = armGetSystemTick(), began = second;
    for (;;) {
        svcSleepThread(1000000);
        uint64_t now = armGetSystemTick();
        bool last = __atomic_load_n(&finishing, __ATOMIC_ACQUIRE);
        sample();
        if (now - second < frequency && !last) continue;
        threads_refresh(now - second);
        second = now;
        if (now - began < period * frequency && !last) continue;
        report(now - began);
        began = now;
        if (last) __atomic_store_n(&finishing, 0, __ATOMIC_RELEASE);
    }
}

void host_notes(HostNotes *out) { *out = (HostNotes){switch_journal_size(), reported, period ? reports + 1 : 0, samples_count}; }

void switch_profile_start(uint32_t seconds) {
    if (!seconds) return;
    period = seconds;
    if (R_SUCCEEDED(threadCreate(&sampler, run, NULL, stack, sizeof stack, PRIORITY, -2))) threadStart(&sampler);
}

void switch_profile_finish(void) {
    if (!period) return;
    __atomic_store_n(&finishing, 1, __ATOMIC_RELEASE);
    for (uint32_t k = 0; k < FINISH_TRIES && __atomic_load_n(&finishing, __ATOMIC_ACQUIRE); ++k) svcSleepThread(5000000);
}

static bool thread_pause(Handle handle) {
    for (uint32_t k = 0; k < TRIES; ++k) {
        if (R_SUCCEEDED(svcSetThreadActivity(handle, ThreadActivity_Paused))) return true;
        svcSleepThread(1000000);
    }
    return false;
}

uint32_t host_threads_where(HostPlace *out, uint32_t room) {
    static SwitchThread list[THREADS];
    uint32_t count = switch_threads(list, room < THREADS ? room : THREADS), found = 0;
    for (uint32_t k = 0; k < count; ++k) {
        if (list[k].handle == threadGetCurHandle() || !thread_pause(list[k].handle)) continue;
        ThreadContext context;
        if (R_SUCCEEDED(svcGetThreadContext3(&context, list[k].handle))) {
            HostPlace *place = &out[found++];
            memcpy(place->name, list[k].name, sizeof place->name);
            frames_walk(place, context.pc.x, context.lr, context.fp);
        }
        svcSetThreadActivity(list[k].handle, ThreadActivity_Runnable);
    }
    return found;
}
