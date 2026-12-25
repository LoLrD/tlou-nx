#include "runtime.h"
#include "sizes.h"

enum { OPTIONS = 0x181A770, DETAILS = 0x38C, DETAILS_OF_THE_GAME = 0x398 };
enum { CROWD_MOST = 0x1575E50, NO_LIMIT = -1, REPORT_FRAMES = 600 };
enum { FRAME_SETTINGS = 0xE0, SUN_SHADOWS = 0xF0, SUN_NEAR = 0x3A8, SUN_FAR = 0x3AC };

GuestFn f_0007830_original, f_000ef90_original, f_00fd1b0;

static float part(Setting setting, u64 most) {
    u64 percent = option(setting);
    return (float)(percent < 25 ? 25 : percent > most ? most : percent) / 100;
}

static void crowd_limit(void) {
    u64 most = option(SET_CROWD);
    *(i32 *)((u64)game_image() + CROWD_MOST) = most ? (i32)most : NO_LIMIT;
}

static void crowd_report(u64 rsp, Thread *c) {
    static u32 frames;
    if (++frames % REPORT_FRAMES) return;
    V none = {0};
    u32 people = (u32)f_00fd1b0(0, 0, 0, 0, 0, 0, rsp, c, none, none, none, none, none, none, none, none).rax;
    if (people) say("people in the street: %u, the most asked for %u", people, (u32)option(SET_CROWD));
}

GUEST Ret f_0007830(u64 rdi, u64 rsi, u64 rdx, u64 rcx, u64 r8, u64 r9, u64 rsp, Thread *c, V x0, V x1, V x2, V x3, V x4, V x5, V x6, V x7) {
    Ret done = f_0007830_original(rdi, rsi, rdx, rcx, r8, r9, rsp, c, x0, x1, x2, x3, x4, x5, x6, x7);
    u64 options = (u64)game_image() + OPTIONS;
    *(float *)(options + DETAILS) = *(const float *)(options + DETAILS_OF_THE_GAME) * part(SET_FAR_DETAILS, 100);
    crowd_limit();
    crowd_report(rsp, c);
    return done;
}

GUEST Ret f_000ef90(u64 frame, u64 rsi, u64 rdx, u64 rcx, u64 r8, u64 r9, u64 rsp, Thread *c, V x0, V x1, V x2, V x3, V x4, V x5, V x6, V x7) {
    static const u32 distances[] = {SUN_SHADOWS, SUN_NEAR, SUN_FAR};
    Ret done = f_000ef90_original(frame, rsi, rdx, rcx, r8, r9, rsp, c, x0, x1, x2, x3, x4, x5, x6, x7);
    u64 settings = *(const u64p *)(frame + FRAME_SETTINGS);
    for (u32 k = 0; k < sizeof distances / sizeof *distances; ++k) *(float *)(settings + distances[k]) *= part(SET_SHADOW_DISTANCE, shadows_farthest());
    return done;
}
