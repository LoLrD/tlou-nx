#include "sizes.h"

enum { SUN_WIDTH = 0x7A44, SUN_HEIGHT = 0x7A48, LAMP_SIZE = 0x7A4C, STEP = 128 };

static void shrink(u64 at, u64 percent) {
    u32p *size = (u32p *)at;
    *size = (u32)(*size * percent / 100 / STEP * STEP);
}

void shadows_shrink(u64 targets) {
    u64 percent = option(SET_SHADOW_SIZE);
    percent = percent < 25 ? 25 : percent > 100 ? 100 : percent;
    shrink(targets + SUN_WIDTH, percent);
    shrink(targets + SUN_HEIGHT, percent);
    shrink(targets + LAMP_SIZE, percent);
    say("shadow maps: sun %ux%u, lamps %u", *(const u32p *)(targets + SUN_WIDTH), *(const u32p *)(targets + SUN_HEIGHT), *(const u32p *)(targets + LAMP_SIZE));
}
