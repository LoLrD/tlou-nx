#include "runtime.h"

#include <stdlib.h>
#include <string.h>

enum { HOST_STACK = 256 << 10, MAGIC = 0xDEF1649C, INVALID = 0x80590004, NO_PERMISSION = 0x80590005, BAD_STATE = 0x80590006 };
enum { RUNNING = 1, IDLE = 2, FINISHED = 3 };

typedef struct Fiber {
    Thread context;
    void *sp;
    u8 *stack;
    GuestFn *entry;
    u64 initial, passed;
    u8 *guest_stack;
    u64 guest_size;
    struct Fiber *spare;
} Fiber;

typedef struct {
    u32 magic, state;
    GuestFn *entry;
    u64 initial;
    u8 *stack;
    u64 size;
    char name[32];
    Fiber *fiber;
} GuestFiber;

typedef struct {
    u64 size;
    GuestFn *entry;
    u64 initial;
    u8 *stack;
    u64 stack_size;
    char name[32];
    u64 margin;
} FiberInfo;

typedef struct {
    void *sp;
    GuestFiber *current, *leaving;
    u64 returned;
} Host;

void host_stack_switch(void **save, void *load);
void host_stack_start(void);

static Fiber *spares;
static u32 spares_lock;

static Host *host_of(GuestThread *thread) {
    static _Thread_local Host *mine;
    (void)thread;
    if (!mine) mine = calloc(1, sizeof *mine);
    return mine;
}
static __attribute__((noinline)) Host *host_now_here(void) {
    __asm__ volatile("" : : : "memory");
    return host_of(thread_current());
}

static void settle(void) {
    Host *host = host_now_here();
    if (!host->leaving) return;
    __atomic_store_n(&host->leaving->state, IDLE, __ATOMIC_RELEASE);
    host->leaving = NULL;
}

static void adopt(GuestFiber *fiber) {
    GuestThread *thread = thread_current();
    fiber->fiber->context.host = thread;
    fiber->fiber->context.fs = thread->main.fs;
}

static void fiber_main(void *argument) {
    GuestFiber *guest = argument;
    settle();
    Fiber *fiber = guest->fiber;
    u64 top = (u64)fiber->guest_stack + fiber->guest_size;
    guest_call_at(top + 192, &fiber->context, fiber->entry, fiber->initial, fiber->passed, 0, 0);
    stop("fiber %s returned", guest->name);
}

static void prepare(GuestFiber *guest) {
    Fiber *fiber = guest->fiber;
    u64 *frame = (u64 *)(fiber->stack + HOST_STACK - 256);
    memset(frame, 0, 176);
    frame[0] = (u64)guest;
    frame[1] = (u64)fiber_main;
    frame[11] = (u64)host_stack_start;
    fiber->sp = frame;
}

i32 IMPORT(_sceFiberInitializeImpl)(GuestFiber *guest, const char *name, GuestFn *entry, u64 initial, u8 *stack, u64 size, u64 rsp) {
    if (!guest || !entry) return (i32)INVALID;
    lock_take(&spares_lock);
    Fiber *fiber = spares;
    if (fiber) spares = fiber->spare;
    lock_give(&spares_lock);
    if (!fiber) {
        fiber = calloc(1, sizeof *fiber);
        fiber->stack = host_reserve(HOST_STACK, 0x4000);
    }
    fiber->context = (Thread){.mxcsr = 0x9FC0, .fiber = &fiber->context};
    fiber->entry = entry;
    fiber->initial = initial;
    fiber->guest_stack = stack;
    fiber->guest_size = size;
    *guest = (GuestFiber){MAGIC, IDLE, entry, initial, stack, size, "", fiber};
    strlcpy(guest->name, name ? name : "", sizeof guest->name);
    prepare(guest);
    return 0;
}

i32 IMPORT(sceFiberOptParamInitialize)(u32 *parameters) {
    memset(parameters, 0, 128);
    return 0;
}

i32 IMPORT(sceFiberFinalize)(GuestFiber *guest) {
    if (guest->state != IDLE) return (i32)BAD_STATE;
    guest->state = FINISHED;
    lock_take(&spares_lock);
    guest->fiber->spare = spares;
    spares = guest->fiber;
    lock_give(&spares_lock);
    guest->fiber = NULL;
    return 0;
}

static bool claim(GuestFiber *guest) {
    u32 seen = IDLE;
    return __atomic_compare_exchange_n(&guest->state, &seen, RUNNING, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
}

i32 IMPORT(sceFiberRun)(GuestFiber *guest, u64 passed, u64 *returned) {
    Host *host = host_now_here();
    if (host->current) return (i32)NO_PERMISSION;
    if (!claim(guest)) return (i32)BAD_STATE;
    guest->fiber->passed = passed;
    adopt(guest);
    host->current = guest;
    host_stack_switch(&host->sp, guest->fiber->sp);
    host = host_now_here();
    settle();
    host->current = NULL;
    if (returned) *returned = host->returned;
    return 0;
}

i32 IMPORT(sceFiberSwitch)(GuestFiber *guest, u64 passed, u64 *received) {
    Host *host = host_now_here();
    GuestFiber *self = host->current;
    if (!self) return (i32)NO_PERMISSION;
    if (!claim(guest)) return (i32)BAD_STATE;
    guest->fiber->passed = passed;
    adopt(guest);
    host->leaving = self;
    host->current = guest;
    host_stack_switch(&self->fiber->sp, guest->fiber->sp);
    settle();
    if (received) *received = self->fiber->passed;
    return 0;
}

i32 IMPORT(sceFiberReturnToThread)(u64 value, u64 *received) {
    Host *host = host_now_here();
    GuestFiber *self = host->current;
    if (!self) return (i32)NO_PERMISSION;
    host->returned = value;
    host->leaving = self;
    host_stack_switch(&self->fiber->sp, host->sp);
    settle();
    if (received) *received = self->fiber->passed;
    return 0;
}

i32 IMPORT(sceFiberGetSelf)(GuestFiber **out) {
    GuestFiber *self = host_now_here()->current;
    if (!self) return (i32)NO_PERMISSION;
    *out = self;
    return 0;
}

i32 IMPORT(sceFiberGetInfo)(GuestFiber *guest, FiberInfo *info) {
    info->entry = guest->entry;
    info->initial = guest->initial;
    info->stack = guest->stack;
    info->stack_size = guest->size;
    memcpy(info->name, guest->name, sizeof info->name);
    info->margin = ~0ull;
    return 0;
}

i32 IMPORT(sceFiberRename)(GuestFiber *guest, const char *name) {
    strlcpy(guest->name, name ? name : "", sizeof guest->name);
    return 0;
}
