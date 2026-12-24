#include "icons.h"
#include "panel.h"

#include <math.h>
#include <string.h>

#include "../gpu/pm4/render.h"
#include "canvas.h"
#include "menu.h"

enum { LARGEST = 96, TOLD = 8, GREY = 0xFFA6A6A6u, FILL_ALPHA = 180 };

typedef struct {
    const char *text;
    float width, height, corner;
    u32 size;
} Look;

static const Look looks[] = {
    [ICON_CROSS] = {"A", 45, 45, 22.5f, 34},  [ICON_CIRCLE] = {"B", 45, 45, 22.5f, 34}, [ICON_SQUARE] = {"Y", 45, 45, 22.5f, 34}, [ICON_TRIANGLE] = {"X", 45, 45, 22.5f, 34}, [ICON_L1] = {"L", 43, 25, 5, 24},
    [ICON_R1] = {"R", 43, 25, 5, 24},         [ICON_L2] = {"ZL", 43, 31, 6, 25},        [ICON_R2] = {"ZR", 43, 31, 6, 25},        [ICON_OPTIONS] = {"+", 40, 40, 20, 40},      [ICON_TOUCHPAD] = {"–", 40, 40, 20, 40},
};

static float inside(const Look *look, float x, float y) {
    float dx = fabsf(x) - look->width / 2 + look->corner, dy = fabsf(y) - look->height / 2 + look->corner;
    float away = hypotf(fmaxf(dx, 0), fmaxf(dy, 0)) + fminf(fmaxf(dx, dy), 0) - look->corner;
    return -away;
}

static float share(float value) { return value < 0 ? 0 : value > 1 ? 1 : value; }

static void shape_draw(const Canvas *to, const Look *look) {
    for (u32 y = 0; y < to->height; ++y)
        for (u32 x = 0; x < to->width; ++x) {
            float depth = inside(look, (float)x + 0.5f - (float)to->width / 2, (float)y + 0.5f - (float)to->height / 2);
            float whole = share(depth + 0.5f), rim = whole - share(depth - 1.5f);
            u32 grey = (u32)(rim * (GREY & 255) + 0.5f), alpha = (u32)(rim * 255 + (whole - rim) * FILL_ALPHA + 0.5f);
            to->pixels[y * to->width + x] = alpha << 24 | grey * 0x10101u;
        }
}

static u32 plain(u32 pixel) {
    u32 alpha = pixel >> 24, grey = alpha ? (pixel & 255) * 255 / alpha : 0;
    return alpha << 24 | (grey > 255 ? 255 : grey) * 0x10101u;
}

static void cell_draw(const IconCell *cell, u8 *pixels, u64 row) {
    static u32 room[LARGEST * LARGEST];
    const Canvas canvas = {room, cell->width, cell->height};
    const Look *look = &looks[cell->icon];
    shape_draw(&canvas, look);
    canvas_text(&canvas, (cell->width - text_width(look->size, look->text)) / 2, cell->height / 2 + look->size * 3 / 10, look->size, GREY, look->text);
    for (u32 y = 0; y < cell->height; ++y)
        for (u32 x = 0; x < cell->width; ++x) memcpy(pixels + (cell->y + y) * row + (cell->x + x) * 4ull, &(u32){plain(room[y * cell->width + x])}, 4);
}

static u64 atlas_at;

void icons_changed(void) {
    if (atlas_at) render_reload(atlas_at, game_icons.width * game_icons.height * 4ull);
}

static u64 print_of(u64 address) {
    const u64 *words = (const u64 *)address;
    u64 hash = 0xCBF29CE484222325ull;
    for (u32 k = 0; k < game_icons.width * game_icons.height / 2; ++k) hash = (hash ^ words[k]) * 0x100000001B3ull;
    return hash;
}

void picture_loaded(u64 address, u32 width, u32 height, u32 bits, u8 *pixels, u64 row) {
    static u32 told;
    if (width != game_icons.width || height != game_icons.height || bits != 32) return;
    u64 print = print_of(address);
    if (print != game_icons.print) {
        if (told++ < TOLD) say("buttons: the picture at %#llx is not the one with the icons, its print is %#llx", address, print);
        return;
    }
    atlas_at = address;
    if (!buttons_by_letter()) return;
    for (u32 k = 0; k < game_icons.cell_count; ++k) cell_draw(&game_icons.cells[k], pixels, row);
    say("buttons: icons of the console drawn at %#llx", address);
}
