#include "../../menu/notice.h"
#include "host.h"
#include "memory_switch.h"

#include <stdio.h>
#include <stdlib.h>
#include <switch.h>

enum { WIDTH = 1280, HEIGHT = 720, BUFFERS = 2, FRAME = 16666667 };

static const uint64_t LEAST_MEMORY = 2ull << 30;

static bool notice_show(Framebuffer *to) {
    if (R_FAILED(framebufferCreate(to, nwindowGetDefault(), WIDTH, HEIGHT, PIXEL_FORMAT_RGBA_8888, BUFFERS))) return false;
    if (R_FAILED(framebufferMakeLinear(to))) return framebufferClose(to), false;
    u32 row = 0;
    uint32_t *pixels = framebufferBegin(to, &row);
    notice_draw(pixels, row / sizeof *pixels, HEIGHT);
    framebufferEnd(to);
    return true;
}

static void button_wait(void) {
    PadState pad;
    padConfigureInput(8, HidNpadStyleSet_NpadStandard);
    padInitializeAny(&pad);
    padUpdate(&pad);
    while (appletMainLoop()) {
        svcSleepThread(FRAME);
        padUpdate(&pad);
        if (padGetButtonsDown(&pad) & (HidNpadButton_A | HidNpadButton_B | HidNpadButton_Plus)) return;
    }
}

void switch_memory_check(void) {
    u64 total = 0, program = 0;
    svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    if (total >= LEAST_MEMORY) return;
    svcGetInfo(&program, InfoType_ProgramId, CUR_PROCESS_HANDLE, 0);
    char text[160];
    host_log(text, (size_t)snprintf(text, sizeof text, "process memory %llu MB, program %016llx: too little for the game, started from the album; the player is told and the port leaves\n", (unsigned long long)total >> 20, (unsigned long long)program));
    switch_journal_finish();
    Framebuffer shown;
    if (notice_show(&shown)) button_wait(), framebufferClose(&shown);
    exit(0);
}
