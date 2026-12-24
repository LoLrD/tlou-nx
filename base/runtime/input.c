#include "../gpu/pm4/pm4.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { HANDLE = 1, STEPS = 256 };

typedef struct {
    u32 buttons;
    u8 left[2], right[2], triggers[2], pad[2];
    float orientation[4], acceleration[3], rotation[3];
    u8 touches[24];
    u8 connected;
    u64 time;
    u8 extension[16];
    u8 connections, reserved[15];
} PadState;

typedef struct {
    u64 start, end;
    u32 buttons;
    i32 stick, value;
} Step;

_Static_assert(sizeof(PadState) == 120, "pad layout");

static Step steps[STEPS];
static u32 step_count;

static const struct {
    const char *name;
    u32 button;
} names[] = {
    {"cross", 0x4000}, {"circle", 0x2000}, {"square", 0x8000}, {"triangle", 0x1000}, {"options", 8}, {"up", 0x10}, {"right", 0x20}, {"down", 0x40}, {"left", 0x80},
    {"l1", 0x400}, {"r1", 0x800}, {"l2", 0x100}, {"r2", 0x200}, {"l3", 2}, {"r3", 4}, {"touch", 0x100000},
};
static const char *const sticks[] = {"lx", "ly", "rx", "ry"};

void input_start(void) {
    const char *at = getenv("INPUT");
    while (at && *at) {
        char *next, name[16];
        if (step_count == STEPS) stop("the input script is longer than %d steps", STEPS);
        Step step = {.start = (u64)(strtod(at, &next) * 1000), .stick = -1};
        step.end = step.start + 250;
        if (*next == '-') step.end = (u64)(strtod(next + 1, &next) * 1000);
        if (*next != ':') stop("input script: a colon is missing at %s", next);
        size_t size = strcspn(++next, "=, ");
        snprintf(name, sizeof name, "%.*s", (int)size, next);
        next += size;
        for (size_t k = 0; k < sizeof names / sizeof *names; ++k)
            if (!strcmp(name, names[k].name)) step.buttons = names[k].button;
        for (i32 k = 0; k < 4; ++k)
            if (!strcmp(name, sticks[k])) step.stick = k;
        if (!step.buttons && step.stick < 0) stop("input script: %s is not a button", name);
        if (*next == '=') step.value = (i32)strtol(next + 1, &next, 10);
        steps[step_count++] = step;
        at = next + strspn(next, ", ");
    }
}

static void scripted(PadState *out) {
    static u64 began;
    if (!began) began = host_now();
    u64 now = (host_now() - began) / 1000000;
    for (u32 k = 0; k < step_count; ++k) {
        if (now < steps[k].start || now >= steps[k].end) continue;
        out->buttons |= steps[k].buttons;
        if (steps[k].buttons == 0x100) out->triggers[0] = 255;
        if (steps[k].buttons == 0x200) out->triggers[1] = 255;
        if (steps[k].stick >= 0) (steps[k].stick < 2 ? out->left : out->right)[steps[k].stick & 1] = (u8)steps[k].value;
    }
}

static void neutral(PadState *out) {
    memset(out, 0, sizeof *out);
    out->left[0] = out->left[1] = out->right[0] = out->right[1] = 128;
    out->orientation[3] = 1;
    out->acceleration[1] = 1;
    out->connected = 1;
    out->connections = 1;
    out->time = host_now() / 1000;
    scripted(out);
}

i32 IMPORT(scePadInit)(void) { return 0; }
i32 IMPORT(scePadOpen)(i32 user, i32 type, i32 index, const void *parameters) { return HANDLE; }
i32 IMPORT(scePadReadState)(i32 handle, PadState *out) { return neutral(out), 0; }
i32 IMPORT(scePadRead)(i32 handle, PadState *out, i32 count) { return neutral(out), 1; }
i32 IMPORT(scePadGetControllerInformation)(i32 handle, u8 *out) {
    memset(out, 0, 28);
    *(float *)out = 44.86f;
    *(u16 *)(out + 4) = 1920;
    *(u16 *)(out + 6) = 942;
    out[8] = 2;
    out[9] = 2;
    out[10] = 0;
    out[11] = 1;
    out[12] = 1;
    return 0;
}
i32 IMPORT(scePadSetLightBar)(i32 handle, const u8 *colour) { return 0; }
i32 IMPORT(scePadSetVibration)(i32 handle, const u8 *strength) { return 0; }
