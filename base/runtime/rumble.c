#include "rumble.h"

#include <math.h>

#include "runtime.h"

enum { LOOK_NS = 100000000, FORGOTTEN_NS = 500000000, STACK = 64 << 10, STRONGEST = 3 };

static struct {
    u32 motors, rang, started;
    u64 asked_at;
} asked;

static HostRumble bands(u32 motors) {
    u64 strength = option(SET_RUMBLE);
    float low = (float)(motors >> 8) / 255, high = (float)(motors & 255) / 255;
    float share = (float)(strength > STRONGEST ? STRONGEST : strength) / STRONGEST / fmaxf(1, low + high);
    return (HostRumble){low * share, high * share};
}

static bool forgotten(u32 motors) {
    if (host_now() <= __atomic_load_n(&asked.asked_at, __ATOMIC_RELAXED) + FORGOTTEN_NS) return false;
    __atomic_compare_exchange_n(&asked.motors, &motors, 0, false, __ATOMIC_RELAXED, __ATOMIC_RELAXED);
    return true;
}

static bool play(void) {
    u32 motors = __atomic_load_n(&asked.motors, __ATOMIC_ACQUIRE);
    if (motors && forgotten(motors)) motors = 0;
    host_rumble(bands(host_focused() ? motors : 0));
    return motors;
}

static void rumble_main(void *unused) {
    for (;;) {
        u32 seen = __atomic_load_n(&asked.rang, __ATOMIC_ACQUIRE);
        host_wait(&asked.rang, seen, play() ? LOOK_NS : HOST_FOREVER);
    }
}

void rumble_set(u8 heavy, u8 light) {
    u32 motors = option(SET_RUMBLE) ? (u32)heavy << 8 | light : 0;
    __atomic_store_n(&asked.asked_at, host_now(), __ATOMIC_RELAXED);
    if (__atomic_exchange_n(&asked.motors, motors, __ATOMIC_RELEASE) == motors) return;
    if (!__atomic_exchange_n(&asked.started, 1, __ATOMIC_RELAXED)) host_thread_start(rumble_main, NULL, STACK, "rumble", HOST_PRIORITY_NORMAL, HOST_ANY_CORE);
    __atomic_fetch_add(&asked.rang, 1, __ATOMIC_RELEASE);
    host_wake(&asked.rang, false);
}
