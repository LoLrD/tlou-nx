#include "runtime.h"

enum { NEXT_AREA = 0x153D928, JOB_SYSTEM = 0x1AA4780, FRAME_LIMIT = 0x1177810 };

static const u8 *game;

const u8 *game_image(void) { return game; }

void game_patch(u8 *image) {
    game = image;
    *(u64 *)(image + NEXT_AREA) = GAME_AREAS;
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
