#include "runtime.h"

enum { SCHEDULER = 0x1AA4780, WAITING = 0x4EE0, QUEUES = 0x4F10 };
enum { PRIORITIES = 8, QUEUE_SIZE = 0x2078, WOKEN = 0x2038 };
enum { JOBS = 8, WORKERS = 0x38, EVERY_WORKER = 0x3F };
enum { NOBODY, ONE, ALL };

GuestFn f_0c87310_original, f_0c875f0_original, f_0c89380_original, f_0c89c70_original;

static _Thread_local u32 to_wake;
static _Thread_local bool suspending;

static u64 scheduler(void) { return *(const u64 *)(game_image() + SCHEDULER); }

static bool any_woken(void) {
    u64 queues = *(const u64 *)(scheduler() + QUEUES), count = 0;
    for (u32 k = 0; k < PRIORITIES; ++k) count += *(const u64 *)(queues + k * QUEUE_SIZE + WOKEN);
    return count;
}

GUEST Ret f_0c87310(u64 array, u64 rsi, u64 rdx, u64 rcx, u64 r8, u64 r9, u64 rsp, Thread *c, V x0, V x1, V x2, V x3, V x4, V x5, V x6, V x7) {
    bool one = *(const u32 *)(array + JOBS) == 1 && (*(const u64 *)(array + WORKERS) & EVERY_WORKER) == EVERY_WORKER;
    to_wake += one ? ONE : ALL;
    return f_0c87310_original(array, rsi, rdx, rcx, r8, r9, rsp, c, x0, x1, x2, x3, x4, x5, x6, x7);
}

GUEST Ret f_0c875f0(u64 rdi, u64 rsi, u64 rdx, u64 rcx, u64 r8, u64 r9, u64 rsp, Thread *c, V x0, V x1, V x2, V x3, V x4, V x5, V x6, V x7) {
    const u64 *waiting = (const u64 *)(scheduler() + WAITING);
    u64 before = *waiting;
    Ret done = f_0c875f0_original(rdi, rsi, rdx, rcx, r8, r9, rsp, c, x0, x1, x2, x3, x4, x5, x6, x7);
    if (*waiting != before) to_wake += ALL;
    return done;
}

GUEST Ret f_0c89380(u64 rdi, u64 rsi, u64 rdx, u64 rcx, u64 r8, u64 r9, u64 rsp, Thread *c, V x0, V x1, V x2, V x3, V x4, V x5, V x6, V x7) {
    suspending = true;
    return f_0c89380_original(rdi, rsi, rdx, rcx, r8, r9, rsp, c, x0, x1, x2, x3, x4, x5, x6, x7);
}

GUEST Ret f_0c89c70(u64 rdi, u64 rsi, u64 rdx, u64 rcx, u64 r8, u64 r9, u64 rsp, Thread *c, V x0, V x1, V x2, V x3, V x4, V x5, V x6, V x7) {
    u32 whom = suspending && any_woken() ? ALL : to_wake;
    suspending = false;
    to_wake = NOBODY;
    Ret done = f_0c89c70_original(rdi, rsi, rdx, rcx, r8, r9, rsp, c, x0, x1, x2, x3, x4, x5, x6, x7);
    if (whom) guest_work(whom == ONE);
    return done;
}
