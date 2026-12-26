#include "passes.h"

#include <math.h>

enum { EYE = 0x240, RIGHT = 0x80, UP = 0x90, AHEAD = 0x130, WIDE = 0xC0, TALL = 0xD0, NEAREST = 0x248, FARTHEST = 0x24C, MAP_ROWS = 0x100 };
enum { AXES = 0x50, PLACE = 0x30, CLOTH = 0xD8, FACES = 0xE0, BONES = 0xE8, PART_BOX = 0x300, TARGETS = 0x17A1290, SUN_WIDTH = 0x7A44, SUN_HEIGHT = 0x7A48, CORNERS = 8, WAYS = 6, SPARE = 16, REPORT_FRAMES = 600 };

typedef struct {
    float x, y;
} Flat;

typedef struct {
    V rows[2];
    Flat corners[CORNERS], ways[WAYS], spare;
    float least[WAYS], most[WAYS];
} Slice;

GuestFn f_0ab33a0_original;

static u64 looked, aside, slices, odd;

static void count(u64 *what) { __atomic_fetch_add(what, 1, __ATOMIC_RELAXED); }

static float dot3(V a, V b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

static float across(Flat a, Flat b) { return a.x * b.x + a.y * b.y; }

static V scaled(V v, float by) { return v * (V){by, by, by, 0}; }

static Flat way_on(const V *rows, V way) { return (Flat){dot3(way, rows[0]), dot3(way, rows[1])}; }

static Flat place_on(const V *rows, V place) {
    Flat way = way_on(rows, place);
    return (Flat){way.x + rows[0][3], way.y + rows[1][3]};
}

static Flat beside(Flat way) { return (Flat){-way.y, way.x}; }

static float room_of(const Slice *slice, Flat way) { return fabsf(way.x) * slice->spare.x + fabsf(way.y) * slice->spare.y; }

void sun_maps_frame(void) {
    static u32 frame;
    if (++frame % REPORT_FRAMES || !slices) return;
    say("sun maps: %llu of %llu draws cast nothing into the picture and were left out; %llu slices, %llu of them did not fit their map", aside, looked, slices, odd);
}

static void bounds(const Slice *slice, Flat way, float *least, float *most) {
    *least = INFINITY, *most = -INFINITY;
    for (u32 k = 0; k < CORNERS; ++k) {
        float at = across(slice->corners[k], way);
        *least = fminf(*least, at), *most = fmaxf(*most, at);
    }
}

static bool slice_fits(const Slice *slice) {
    for (u32 k = 0; k < CORNERS; ++k)
        if (!(fabsf(slice->corners[k].x) <= 1 && fabsf(slice->corners[k].y) <= 1)) return false;
    return true;
}

static bool slice_make(Slice *slice, u64 camera, u64 map, u64 lens) {
    V eye = LSV(camera + EYE), ahead = LSV(camera + AHEAD), right = scaled(LSV(camera + RIGHT), 1 / LSV(camera + WIDE)[0]), up = scaled(LSV(camera + UP), 1 / LSV(camera + TALL)[1]);
    float nearest = *(const float *)(lens + NEAREST), farthest = *(const float *)(lens + FARTHEST);
    slice->rows[0] = LSV(map + MAP_ROWS), slice->rows[1] = LSV(map + MAP_ROWS + 16);
    slice->spare = (Flat){2.0f * SPARE / (float)LS32((u64)game_image() + TARGETS + SUN_WIDTH), 2.0f * SPARE / (float)LS32((u64)game_image() + TARGETS + SUN_HEIGHT)};
    for (u32 k = 0; k < CORNERS; ++k) {
        V side = ahead + (k & 1 ? right : -right) + (k & 2 ? up : -up);
        slice->corners[k] = place_on(slice->rows, eye + scaled(side, k & 4 ? farthest : nearest));
        if (k & 4) slice->ways[k & 3] = beside(way_on(slice->rows, side));
    }
    slice->ways[4] = beside(way_on(slice->rows, right)), slice->ways[5] = beside(way_on(slice->rows, up));
    for (u32 k = 0; k < WAYS; ++k) bounds(slice, slice->ways[k], &slice->least[k], &slice->most[k]);
    count(&slices);
    if (slice_fits(slice)) return true;
    count(&odd);
    return false;
}

static bool apart(const Slice *slice, Flat middle, const Flat *sides, Flat way, float least, float most) {
    float at = across(middle, way), reach = room_of(slice, way);
    for (u32 k = 0; k < 3; ++k) reach += fabsf(across(sides[k], way)) / 2;
    return at + reach < least || at - reach > most;
}

bool sun_part_aside(u64 part, u64 mesh) {
    const Slice *slice = thread_current()->pass;
    if (!slice || LS64(mesh + BONES) || LS64(mesh + CLOTH) || LS64(mesh + FACES)) return false;
    V low = LSV(part + PART_BOX), size = LSV(part + PART_BOX + 16) - low, middle = LSV(mesh + AXES + PLACE);
    Flat sides[3];
    for (u32 k = 0; k < 3; ++k) {
        V axis = LSV(mesh + AXES + 16 * k);
        sides[k] = way_on(slice->rows, scaled(axis, size[k]));
        middle += scaled(axis, low[k] + size[k] / 2);
    }
    Flat at = place_on(slice->rows, middle);
    bool out = false;
    for (u32 k = 0; k < WAYS && !out; ++k) out = apart(slice, at, sides, slice->ways[k], slice->least[k], slice->most[k]);
    for (u32 k = 0; k < 3 && !out; ++k) {
        float least, most;
        Flat way = beside(sides[k]);
        bounds(slice, way, &least, &most);
        out = apart(slice, at, sides, way, least, most);
    }
    count(&looked);
    if (out) count(&aside);
    return out;
}

Ret sun_draw(u64 camera, u64 commands, u64 rdx, u64 view, u64 lens, u64 rsp, Thread *c, V x1) {
    Slice slice;
    GuestThread *thread = thread_current();
    if (option(SET_SKIP_ASIDE) && slice_make(&slice, camera, LS64(rsp + ARGUMENT_SHOT), lens)) thread->pass = &slice;
    Ret done = f_0ab33a0_original(0, commands, rdx, SUN_PASS, view, lens, rsp, c, (V){0}, x1, (V){0}, (V){0}, (V){0}, (V){0}, (V){0}, (V){0});
    thread->pass = NULL;
    return done;
}
