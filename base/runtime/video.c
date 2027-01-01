#include "../gpu/pm4/pm4.h"

#include <string.h>

enum { BUFFERS = 16, WAITERS = 8, FLIP_EVENT = 6, REFRESH_NS = 16683350, REFRESH_RATE = 60, SECOND_NS = 1000000000 };

typedef struct {
    u32 format, tiling, aspect, width, height, pitch;
    u64 reserved[2];
} BufferAttribute;

typedef struct {
    u32 width, height, pane_width, pane_height;
    u64 refresh;
    float inches;
    u16 flags, reserved;
    u32 more[3];
} Resolution;

static struct {
    Queue *queue;
    u64 user;
} waiters[WAITERS];
static u64 buffers[BUFFERS];
static BufferAttribute attribute;
static struct {
    i32 index;
    i64 argument;
} pending[BUFFERS];
static u32 guard, count, waiting, rate, event_lock;
static u64 flips, labels[BUFFERS];
static float light = 1;
#if WITH_COUNTS
void count_start(void);
#endif

u64 *video_labels(void) { return labels; }

u64 video_flips(void) { return __atomic_load_n(&flips, __ATOMIC_RELAXED); }

float video_gamma(void) {
    float value;
    __atomic_load(&light, &value, __ATOMIC_RELAXED);
    return value;
}

static u64 flip_gap(void) {
    u64 limit = option(SET_FRAME_LIMIT), least = limit ? REFRESH_RATE / limit : 1;
    return least > rate + 1 ? least : rate + 1;
}

static u64 next_due(u64 due, u64 tick) {
    u64 gap = flip_gap();
    return (tick - due < gap ? due : tick) + gap;
}

static void rate_tell(u64 now) {
    static const u64 told[] = {10 * REFRESH_RATE, 60 * REFRESH_RATE};
    static u64 first, before, refreshes;
    u64 gap = now - before, had = refreshes;
    before = now;
    if (!first || gap > SECOND_NS) {
        first = now;
        refreshes = 0;
        return;
    }
    refreshes += (gap + REFRESH_NS / 2) / REFRESH_NS;
    for (u32 k = 0; k < sizeof told / sizeof *told; ++k)
        if (had < told[k] && refreshes >= told[k]) say("screen: %.3f refreshes a second, counted over %llu", (double)refreshes * SECOND_NS / (double)(now - first), refreshes);
}

static u64 refresh_next(u64 before) {
    if (host_refresh_wait()) {
        u64 now = host_now();
        rate_tell(now);
        return now;
    }
    u64 next = before + host_refresh_length(), now = host_now();
    if (next <= now) return now;
    host_sleep(next - now);
    return next;
}

static void refresh(void *unused) {
    u64 next = host_now(), due = 0;
    for (u64 tick = 0;; ++tick) {
        next = refresh_next(next);
        screen_refreshed();
        if (tick < due) continue;
        i64 argument = 0;
        bool flipped = false;
        lock_take(&guard);
        if (count) {
            static i32 shown = -1;
            argument = pending[0].argument;
            if (shown >= 0) __atomic_store_n(&labels[shown], 0, __ATOMIC_RELEASE);
            shown = pending[0].index;
            memmove(&pending[0], &pending[1], --count * sizeof *pending);
            flipped = true;
        }
        lock_give(&guard);
        if (!flipped) continue;
        due = next_due(due, tick);
        __atomic_add_fetch(&flips, 1, __ATOMIC_RELAXED);
#if WITH_COUNTS
        count_start();
#endif
        lock_take(&event_lock);
        for (u32 k = 0; k < waiting; ++k) queue_trigger(waiters[k].queue, FLIP_EVENT, FILTER_VIDEO, argument << 16, NULL);
        lock_give(&event_lock);
    }
}

bool video_screen(i32 index, Screen *out) {
    if (index < 0 || index >= BUFFERS || !buffers[index]) return false;
    *out = (Screen){buffers[index], attribute.width, attribute.height, attribute.pitch, attribute.format, attribute.tiling};
    return true;
}

void video_start(void) {
    if (!host_thread_start(refresh, NULL, 256 << 10, "refresh", HOST_PRIORITY_GPU, HOST_ANY_CORE)) stop("cannot start the refresh thread");
}

i32 video_submit(i32 index, i64 argument) {
    if (index >= 0 && index < BUFFERS) __atomic_store_n(&labels[index], 1, __ATOMIC_RELEASE);
    lock_take(&guard);
    if (count == BUFFERS) stop("too many flips waiting");
    pending[count].index = index;
    pending[count++].argument = argument;
    lock_give(&guard);
    return 0;
}

i32 IMPORT(sceVideoOutOpen)(i32 user, i32 bus, i32 index, const void *parameters) { return 1; }
void IMPORT(sceVideoOutSetBufferAttribute)(BufferAttribute *out, u32 format, u32 tiling, u32 aspect, u32 width, u32 height, u64 rsp) {
    *out = (BufferAttribute){format, tiling, aspect, width, height, *(u32 *)(rsp + 8), {0, 0}};
}
i32 IMPORT(sceVideoOutRegisterBuffers)(i32 handle, i32 start, const u64 *addresses, i32 number, const BufferAttribute *about) {
    attribute = *about;
    for (i32 k = 0; k < number; ++k) buffers[start + k] = addresses[k];
    say("screen: %d buffers %ux%u pitch %u format %#x tiling %u", number, attribute.width, attribute.height, attribute.pitch, attribute.format, attribute.tiling);
    return 0;
}
i32 IMPORT(sceVideoOutUnregisterBuffers)(i32 handle, i32 set) { return 0; }
i32 IMPORT(sceVideoOutSetFlipRate)(i32 handle, i32 value) { return rate = (u32)value, 0; }
void video_events_remove_queue(Queue *queue) {
    lock_take(&event_lock);
    for (u32 k = 0; k < waiting;) {
        if (waiters[k].queue == queue) waiters[k] = waiters[--waiting];
        else ++k;
    }
    lock_give(&event_lock);
}

i32 IMPORT(sceVideoOutAddFlipEvent)(Queue *queue, i32 handle, u64 user) {
    lock_take(&event_lock);
    bool found = false;
    for (u32 k = 0; k < waiting; ++k) {
        if (waiters[k].queue == queue) {
            waiters[k].user = user;
            found = true;
            break;
        }
    }
    if (!found) {
        if (waiting == WAITERS) {
            lock_give(&event_lock);
            stop("too many flip event waiters");
        }
        waiters[waiting].queue = queue;
        waiters[waiting++].user = user;
    }
    queue_add(queue, FLIP_EVENT, FILTER_VIDEO, user);
    lock_give(&event_lock);
    return 0;
}
i32 IMPORT(sceVideoOutSubmitFlip)(i32 handle, i32 index, i32 mode, i64 argument) { return video_submit(index, argument); }
i32 IMPORT(sceVideoOutIsFlipPending)(i32 handle) { return (i32)count; }
i32 IMPORT(sceVideoOutGetResolutionStatus)(i32 handle, Resolution *out) {
    *out = (Resolution){1920, 1080, 1920, 1080, 3, 50.0f, 0, 0, {0}};
    return 0;
}
i32 IMPORT(sceVideoOutGetDeviceCapabilityInfo_)(i32 handle, u64 *out) { return *out = 0, 0; }
i32 IMPORT(sceVideoOutColorSettingsSetGamma_)(float *settings, float gamma) { return *settings = gamma, 0; }
i32 IMPORT(sceVideoOutAdjustColor_)(i32 handle, float *settings) {
    static bool told;
    if (!told || *settings != video_gamma()) told = true, say("screen: gamma %.3f", (double)*settings);
    __atomic_store(&light, settings, __ATOMIC_RELAXED);
    return 0;
}
i32 IMPORT(sceVideoOutModeSetAny_)(void *mode) { return 0; }
i32 IMPORT(sceVideoOutConfigureOutputMode_)(i32 handle) { return 0; }
