#include "../runtime/measure.h"
#include "canvas.h"
#include "menu.h"

#include <stdio.h>
#include <string.h>

enum { WIDTH = 1248, HEIGHT = 40, MARGIN = 16, SIZE = 28, EDGE = 12 };

static u32 pixels[WIDTH * HEIGHT];
static char note[96];
static Panel panel = {MARGIN, MARGIN, WIDTH, HEIGHT, 0, pixels};

const Panel *progress_panel(void) { return panel.version ? &panel : NULL; }

static void progress_draw(const char *text) {
    const Canvas canvas = {pixels, WIDTH, HEIGHT};
    u64 began = host_now();
    memset(pixels, 0, sizeof pixels);
    u32 width = text_width(SIZE, text) + 2 * EDGE;
    canvas_fill(&canvas, 0, 0, width < WIDTH ? width : WIDTH, HEIGHT, 0xA0000000);
    canvas_text(&canvas, EDGE, 30, SIZE, 0xFFFFFFFF, text);
    panel_drawn(&panel, began);
}

void progress_note(const char *text) { snprintf(note, sizeof note, "%s", text); }

void progress_frame(void) {
    static char drawn[128];
    if (!measure_chosen() && !*note) return;
    const char *text = measure_chosen() ? measure_progress() : note;
    if (panel.version && !strcmp(drawn, text)) return;
    snprintf(drawn, sizeof drawn, "%s", text);
    progress_draw(drawn);
}
