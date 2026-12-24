#include "runtime.h"

enum { JOB_SYSTEM = 0x1AA4780, FRAME_LIMIT = 0x1177810 };

#define AREA_STEP (2ull << 20)

typedef struct {
    u32 megabytes, kind;
    u64 address, more;
} Area;

static const u8 *game;

static u64 area_take(u64 size) {
    static u64 used;
    return host_game_space() + __atomic_fetch_add(&used, (size + AREA_STEP - 1) / AREA_STEP * AREA_STEP, __ATOMIC_RELAXED);
}

GUEST Ret f_0c7b850(u64 size) { return (Ret){.rax = area_take(size)}; }
GUEST Ret f_0c7b920(Area *area, u64 size, u32 kind, u64 more) {
    *area = (Area){(u32)(size >> 20), kind, area_take(size), more};
    return (Ret){.rax = (u64)area};
}

const u8 *game_image(void) { return game; }

void game_patch(u8 *image) {
    game = image;
    *(float *)(image + FRAME_LIMIT) = (float)option("FRAME_LIMIT", 60);
}

void game_report(void) {
    const u8 *jobs = *(const u8 *const *)(game + JOB_SYSTEM);
    if (!jobs) return;
    const u64 *small = *(const u64 *const *)(jobs + 0x4DC0), *large = *(const u64 *const *)(jobs + 0x4DC8);
    say("jobs: %llu small fibers at %p, %llu large at %p, used %#llx %#llx / %#llx %#llx", *(u64 *)(jobs + 0x4DD0), (const void *)small, *(u64 *)(jobs + 0x4DD8),
        (const void *)large, *(u64 *)(jobs + 0x4DE0), *(u64 *)(jobs + 0x4DE8), *(u64 *)(jobs + 0x4E60), *(u64 *)(jobs + 0x4E68));
    for (u32 k = 0; k < 3; ++k) say("  small %u: %#llx %#llx, large %u: %#llx %#llx", k, small[2 * k], small[2 * k + 1], k, large[2 * k], large[2 * k + 1]);
}
