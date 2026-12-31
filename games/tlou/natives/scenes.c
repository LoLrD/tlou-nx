#include "../../../base/runtime/worked.h"
#include "passes.h"

enum { GAME_STATE = 0x1524A70 + 0x18, GAME_FRAME = 0x20, SCENE_ABOUT = 0x38, ABOUT_NEAR = 0x14, ASKED = 64, ALMOST_WHOLE = 0x3F7FFFFF };

static const float USUAL_FRAME = 1.0f / 60, LONG_FRAME = 1.0f / 50, LONGEST_FRAME = 1.0f / 20, MARGIN = 1.125f;

GuestFn f_075db90_original, f_09bb970_original, f_09bdbe0_original, f_0a74fe0;

static u64 asked[ASKED];

static u64 asked_now(u32 who) { return (u64)who << 32 | LS32(LS64((u64)game_image() + GAME_STATE) + GAME_FRAME); }

GUEST Ret f_075db90(u64 scene, u64 rsi, u64 rdx, u64 rcx, u64 r8, u64 r9, u64 rsp, Thread *c, V x0, V x1, V x2, V x3, V x4, V x5, V x6, V x7) {
    float frame = f_0a74fe0(0, 0, 0, 0, 0, 0, rsp, c, x0, x1, x2, x3, x4, x5, x6, x7).x0[0];
    if (!key_did(SET_WHOLE_SCENES, frame > LONG_FRAME && option(SET_WHOLE_SCENES))) return f_075db90_original(scene, rsi, rdx, rcx, r8, r9, rsp, c, x0, x1, x2, x3, x4, x5, x6, x7);
    u64 about = ((GuestFn *)LS64(LS64(scene) + SCENE_ABOUT))(scene, rsi, rdx, rcx, r8, r9, rsp, c, x0, x1, x2, x3, x4, x5, x6, x7).rax;
    float *near = (float *)(about + ABOUT_NEAR), usual = *near;
    *near = usual * MARGIN * (frame < LONGEST_FRAME ? frame : LONGEST_FRAME) / USUAL_FRAME;
    Ret goes_on = f_075db90_original(scene, rsi, rdx, rcx, r8, r9, rsp, c, x0, x1, x2, x3, x4, x5, x6, x7);
    *near = usual;
    return goes_on;
}

GUEST Ret f_09bb970(u64 count, u64 list, u64 rdx, u64 rcx, u64 r8, u64 r9, u64 rsp, Thread *c, V x0, V x1, V x2, V x3, V x4, V x5, V x6, V x7) {
    u32 who = LS32(list);
    __atomic_store_n(&asked[who % ASKED], asked_now(who), __ATOMIC_RELAXED);
    return f_09bb970_original(count, list, rdx, rcx, r8, r9, rsp, c, x0, x1, x2, x3, x4, x5, x6, x7);
}

GUEST Ret f_09bdbe0(u64 count, u64 list, u64 rdx, u64 rcx, u64 r8, u64 r9, u64 rsp, Thread *c, V x0, V x1, V x2, V x3, V x4, V x5, V x6, V x7) {
    u32 who = LS32(list);
    Ret phase = f_09bdbe0_original(count, list, rdx, rcx, r8, r9, rsp, c, x0, x1, x2, x3, x4, x5, x6, x7);
    bool of_the_last = phase.x0[0] >= 1 && __atomic_load_n(&asked[who % ASKED], __ATOMIC_RELAXED) == asked_now(who);
    if (key_did(SET_WHOLE_SCENES, of_the_last && option(SET_WHOLE_SCENES))) phase.rax = ALMOST_WHOLE;
    return phase;
}
