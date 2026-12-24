#include "canvas.h"
#include "menu.h"

#include <stdio.h>

enum { WIDTH = 96, HEIGHT = 40, MARGIN = 16, SIZE = 28, PERIOD_NS = 500000000 };

static u32 pixels[WIDTH * HEIGHT];
static Panel panel = {MARGIN, MARGIN, WIDTH, HEIGHT, 0, pixels};
static bool shown;

const Panel *counter_panel(void) { return shown ? &panel : NULL; }

static void counter_draw(double rate) {
    const Canvas canvas = {pixels, WIDTH, HEIGHT};
    char text[16];
    u64 began = host_now();
    snprintf(text, sizeof text, "%.1f", rate);
    canvas_fill(&canvas, 0, 0, WIDTH, HEIGHT, 0xA0000000);
    canvas_text(&canvas, (WIDTH - text_width(SIZE, text)) / 2, 30, SIZE, 0xFFFFFFFF, text);
    panel_drawn(&panel, began);
}

void counter_frame(void) {
    static u64 since;
    static u32 frames;
    u64 now = host_now();
    if (!option(SET_FRAME_COUNTER)) return (void)(shown = false, since = 0);
    if (!since) return (void)(since = now, frames = 0);
    ++frames;
    if (now - since < PERIOD_NS) return;
    counter_draw(frames * 1e9 / (double)(now - since));
    shown = true;
    since = now;
    frames = 0;
}
