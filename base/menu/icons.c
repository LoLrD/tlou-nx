#include "icons.h"
#include "panel.h"

#include <math.h>
#include <string.h>

#include "../gpu/pm4/render.h"
#include "blocks.h"
#include "canvas.h"
#include "menu.h"

enum { LARGEST = 128, PICTURES = 32, TOLD = 8, GREY = 0xFFA6A6A6u, FILL_ALPHA = 180 };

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
    return look->corner - hypotf(fmaxf(dx, 0), fmaxf(dy, 0)) - fminf(fmaxf(dx, dy), 0);
}

static float share(float value) { return value < 0 ? 0 : value > 1 ? 1 : value; }

static void shape_draw(const Canvas *to, const Look *look, float scale) {
    for (u32 y = 0; y < to->height; ++y)
        for (u32 x = 0; x < to->width; ++x) {
            float depth = inside(look, ((float)x + 0.5f - (float)to->width / 2) / scale, ((float)y + 0.5f - (float)to->height / 2) / scale) * scale;
            float whole = share(depth + 0.5f), rim = whole - share(depth - 2 * scale + 0.5f);
            u32 grey = (u32)(rim * (GREY & 255) + 0.5f), alpha = (u32)(rim * 255 + (whole - rim) * FILL_ALPHA + 0.5f);
            to->pixels[y * to->width + x] = alpha << 24 | grey * 0x10101u;
        }
}

static u32 plain(u32 pixel) {
    u32 alpha = pixel >> 24, grey = alpha ? (pixel & 255) * 255 / alpha : 0;
    return alpha << 24 | (grey > 255 ? 255 : grey) * 0x10101u;
}

static const u32 *cell_draw(const IconCell *cell, float scale) {
    static u32 room[LARGEST * LARGEST];
    const Canvas canvas = {room, cell->width, cell->height};
    const Look *look = &looks[cell->icon];
    u32 size = (u32)((float)look->size * scale);
    shape_draw(&canvas, look, scale);
    canvas_text(&canvas, (cell->width - text_width(size, look->text)) / 2, cell->height / 2 + size * 3 / 10, size, GREY, look->text);
    for (u32 k = 0; k < (u32)cell->width * cell->height; ++k) room[k] = plain(room[k]);
    return room;
}

static void plain_paint(const IconPicture *picture, u8 *pixels, u64 row) {
    for (const IconCell *cell = picture->cells; cell < picture->cells + picture->cell_count; ++cell) {
        const u32 *drawn = cell_draw(cell, picture->scale);
        for (u32 y = 0; y < cell->height; ++y) memcpy(pixels + (cell->y + y) * row + cell->x * 4ull, drawn + y * cell->width, cell->width * 4ull);
    }
}

static u32 least(u32 a, u32 b) { return a < b ? a : b; }

static u8 shrunk(const IconPicture *picture, const u32 *drawn, u32 level, u32 x, u32 y) {
    u32 side = 1u << level, shift = picture->paint == PAINT_COVER ? 24 : 0, sum = 0;
    x = least(x, (picture->width >> level) - 1u), y = least(y, (picture->height >> level) - 1u);
    if (picture->upside_down) y = (picture->height >> level) - 1 - y;
    for (u32 v = 0; v < side; ++v)
        for (u32 h = 0; h < side; ++h) sum += drawn[(y * side + v) * picture->width + x * side + h] >> shift & 255;
    return (u8)(sum / (side * side));
}

static void blocks_paint(const IconPicture *picture, u32 level, u8 *pixels, u64 row) {
    static const u32 *drawn;
    if (!level) drawn = cell_draw(picture->cells, picture->scale);
    for (u32 y = 0; !y || y < picture->height >> level; y += BLOCK_SIDE)
        for (u32 x = 0; !x || x < picture->width >> level; x += BLOCK_SIDE) {
            u8 values[BLOCK_SIDE * BLOCK_SIDE], *out = pixels + y / BLOCK_SIDE * row + x / BLOCK_SIDE * BLOCK_BYTES;
            for (u32 k = 0; k < sizeof values; ++k) values[k] = shrunk(picture, drawn, level, x + k % BLOCK_SIDE, y + k / BLOCK_SIDE);
            if (picture->paint == PAINT_COVER) block_cover(out, values);
            else block_grey(out, values);
        }
}

static u64 places[PICTURES];

static u64 bytes_of(const IconPicture *picture) { return (u64)picture->width * picture->height * (picture->paint == PAINT_PLAIN ? 8 : 1) / 2; }

void icons_changed(void) {
    for (u32 k = 0; k < game_icon_count; ++k)
        if (places[k]) render_reload(places[k], bytes_of(&game_icons[k]));
}

static u64 print_of(u64 address, u64 bytes) {
    const u64 *words = (const u64 *)address;
    u64 hash = 0xCBF29CE484222325ull;
    for (u64 k = 0; k < bytes / 8; ++k) hash = (hash ^ words[k]) * 0x100000001B3ull;
    return hash;
}

static const IconPicture *picture_find(u64 address, u32 width, u32 height, u32 bits) {
    static u32 told;
    u64 print = 0;
    for (u32 k = 0; k < game_icon_count; ++k) {
        const IconPicture *picture = &game_icons[k];
        if (width != picture->width || height != picture->height || bits != (picture->paint == PAINT_PLAIN ? 32 : 64)) continue;
        if (!print) print = print_of(address, bytes_of(picture));
        if (print != picture->print) continue;
        places[k] = address;
        if (buttons_by_letter()) say("buttons: icons of the console drawn at %#llx, picture %u", address, k);
        return picture;
    }
    if (print && bits == 32 && told++ < TOLD) say("buttons: the picture at %#llx is not the one with the icons, its print is %#llx", address, print);
    return NULL;
}

void picture_loaded(u64 address, u32 level, u32 width, u32 height, u32 bits, u8 *pixels, u64 row) {
    static const IconPicture *found;
    static u64 found_at;
    if (!level) found = picture_find(address, width, height, bits), found_at = address;
    if (!found || found_at != address || found->width != width || found->height != height || !buttons_by_letter()) return;
    if (found->paint == PAINT_PLAIN) plain_paint(found, pixels, row);
    else blocks_paint(found, level, pixels, row);
}
