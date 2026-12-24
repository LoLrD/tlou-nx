#include "runtime.h"

enum { SUN_WIDTH = 0x7A44, SUN_HEIGHT = 0x7A48, LAMP_SIZE = 0x7A4C, STEP = 128 };

GuestFn f_0ad4210_original;

static void shrink(u64 at, u64 percent) {
    u32p *size = (u32p *)at;
    *size = (u32)(*size * percent / 100 / STEP * STEP);
}

GUEST Ret f_0ad4210(u64 targets, u64 heap, u64 rdx, u64 rcx, u64 r8, u64 r9, u64 rsp, Thread *c, V x0, V x1, V x2, V x3, V x4, V x5, V x6, V x7) {
    u64 percent = option(SET_SHADOW_SIZE);
    percent = percent < 25 ? 25 : percent > 100 ? 100 : percent;
    shrink(targets + SUN_WIDTH, percent);
    shrink(targets + SUN_HEIGHT, percent);
    shrink(targets + LAMP_SIZE, percent);
    say("shadow maps: sun %ux%u, lamps %u", *(const u32p *)(targets + SUN_WIDTH), *(const u32p *)(targets + SUN_HEIGHT), *(const u32p *)(targets + LAMP_SIZE));
    return f_0ad4210_original(targets, heap, rdx, rcx, r8, r9, rsp, c, x0, x1, x2, x3, x4, x5, x6, x7);
}
