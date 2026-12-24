#include "runtime.h"

#include <string.h>

enum { HANDLE = 1 };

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

_Static_assert(sizeof(PadState) == 120, "pad layout");

static void neutral(PadState *out) {
    memset(out, 0, sizeof *out);
    out->left[0] = out->left[1] = out->right[0] = out->right[1] = 128;
    out->orientation[3] = 1;
    out->acceleration[1] = 1;
    out->connected = 1;
    out->connections = 1;
    out->time = host_now() / 1000;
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
