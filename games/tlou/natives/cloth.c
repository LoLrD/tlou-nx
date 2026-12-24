#include "cloth.h"

#include "runtime.h"

enum { CLOTH = 0x16E18F0, LONGEST_STEP = 0x48, LENGTH_PASSES = 0xD0 };

typedef struct {
    float longest;
    u32 passes;
} Steps;

GuestFn f_093aca0_original;

void cloth_changed(void) {
    static const Steps levels[] = {{0.034f, 2}, {0.0201f, 2}, {0.012f, 3}};
    u64 level = option(SET_CLOTH), cloth = (u64)game_image() + CLOTH;
    const Steps *steps = &levels[level < 1 ? 0 : level > 3 ? 2 : level - 1];
    *(float *)(cloth + LONGEST_STEP) = steps->longest;
    *(u32p *)(cloth + LENGTH_PASSES) = steps->passes;
}

GUEST Ret f_093aca0(u64 cloth, u64 rsi, u64 rdx, u64 rcx, u64 r8, u64 r9, u64 rsp, Thread *c, V x0, V x1, V x2, V x3, V x4, V x5, V x6, V x7) {
    Ret made = f_093aca0_original(cloth, rsi, rdx, rcx, r8, r9, rsp, c, x0, x1, x2, x3, x4, x5, x6, x7);
    cloth_changed();
    return made;
}
