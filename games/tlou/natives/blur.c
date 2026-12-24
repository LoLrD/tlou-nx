#include "runtime.h"

enum { MOTION_BLUR = 0x181A8DD };

GuestFn f_0a8d990_original;

GUEST Ret f_0a8d990(u64 rdi, u64 rsi, u64 rdx, u64 rcx, u64 r8, u64 r9, u64 rsp, Thread *c, V x0, V x1, V x2, V x3, V x4, V x5, V x6, V x7) {
    static bool cut;
    bool wanted = option(SET_MOTION_BLUR);
    if (cut || !wanted) *((u8 *)game_image() + MOTION_BLUR) = wanted;
    cut = !wanted;
    return f_0a8d990_original(rdi, rsi, rdx, rcx, r8, r9, rsp, c, x0, x1, x2, x3, x4, x5, x6, x7);
}
