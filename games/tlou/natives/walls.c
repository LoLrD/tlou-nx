#include "passes.h"
#include "../../../base/gpu/pm4/render.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

enum { PEOPLE = 256, FIGURES_KEPT = 48, FORGOTTEN = 16, VIEWS = 8, SURE = 3, SCENE_LASTS = 2, REPORT_FRAMES = 600 };
enum { SPOTS = 32768, PART_SURE = 12, SURE_BITS = 15, FRAME_AT = 4, FRAMES = 0xFFFFF, NAME_AT = 24 };
enum { DRAWS = 0x148, LOOKS = 0x20, LOOK_ROWS = 0x18, LOOK_SIZE = 0x210, LOOK_FIGURES = 0x205, FIGURE_ROW = 0x20, FIGURE_THERE = 0x10 };
enum { GRID_WIDE = 8, GRID_TALL = 5 };
enum { PERSON_PARTS = 5, WORTH_STAYING = 12, WORTH_GOING_ON = 8, WARM = 20, FIRST_WINDOW = 8, WINDOW = 32, REST_LEAST = 30, REST_MOST = 240 };
enum { STATES = 0x90, STATE_KIND = 0x10, KIND_NAME = 0x18 };
enum { SHOT_LENS = 0xC0, SHOT_DEPTH = 0xE0, SHOT_TO_PICTURE = 0x100, SHOT_EYE = 0x240, LISTENING = 0x178C858 };

typedef struct {
    u64 figures[FIGURES_KEPT];
    u32 count, seen, sure;
} Person;

typedef struct {
    V rows[4], eye;
    u32 frame;
    float wide, depth_far, depth_near;
} View;

typedef struct {
    float left, right, top, bottom, near;
} Area;

typedef enum { COVERED, OUTSIDE, BESIDE, EDGE, OPEN, CLOSE, GAP, WHYS } Why;

static const u32 IN_SCRIPT = 0x25D76468, MOVED_BY_SCRIPT = 0x8772B249;
static const float NEAR = 2.5f, SPARE = 0.5f, SHIFT = 1.5f, MOVED_MOST = 2, GAP_MOST = 1;

static u64 owners[PEOPLE];
static Person people[PEOPLE];
static View views[VIEWS];
static u32 people_lock, clock, scripted;
static u64 spots[SPOTS], parts_asked, parts_covered;
static struct {
    const View *then, *now, *steady;
    FarDepth far;
} known;
static u64 whys[WHYS], asked, covered, off_scene, off_listening, blind, ages, things_asked, things_covered;

static struct {
    V eye, ahead;
    u64 saved, slept;
    u32 from, until, least, settings;
    bool asleep;
} rest;
static const float WENT = 3, TURNED = 0.87f;

static float dot3(V a, V b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

static V all(float value) { return (V){value, value, value, value}; }

static Person *person_of(u64 owner) {
    Person *spare = NULL;
    for (u32 k = 0; k < PEOPLE; ++k) {
        if (owners[k] == owner) return &people[k];
        if (!spare && (!owners[k] || clock - people[k].seen > FORGOTTEN)) spare = &people[k];
    }
    if (spare) *spare = (Person){0}, owners[spare - people] = owner;
    return spare;
}

static u32 figures_of(u64 owner, u64 *out) {
    u64 draws = LS64(owner + DRAWS);
    u32 count = 0;
    for (u32 k = 0; draws && k < LS32(draws + LOOKS); ++k) {
        u64 look = LS64(draws + LOOK_ROWS) + LOOK_SIZE * (u64)k;
        for (u32 n = 0; n < LS8(look + LOOK_FIGURES) && count < FIGURES_KEPT; ++n)
            if (LS64(look + FIGURE_ROW * (u64)n + FIGURE_THERE)) out[count++] = LS64(look + FIGURE_ROW * (u64)n);
    }
    return count;
}

void walls_person(u64 owner) {
    if (!option(SET_SKIP_COVERED)) return;
    u64 figures[FIGURES_KEPT];
    u32 count = figures_of(owner, figures);
    lock_take(&people_lock);
    Person *person = person_of(owner);
    if (person) {
        memcpy(person->figures, figures, sizeof *figures * count);
        person->count = count, person->seen = clock;
    }
    lock_give(&people_lock);
}

static u32 state_of(u64 owner) {
    u64 states = LS64(owner + STATES), state = states ? LS64(states) : 0;
    return state ? LS32(LS64(state + STATE_KIND) + KIND_NAME) : 0;
}

void walls_hero(u64 owner) {
    u32 state = state_of(owner);
    if (state == IN_SCRIPT || state == MOVED_BY_SCRIPT) __atomic_store_n(&scripted, __atomic_load_n(&clock, __ATOMIC_RELAXED), __ATOMIC_RELAXED);
}

static View view_of(u64 shot, u32 frame) {
    View view = {.eye = LSV(shot + SHOT_EYE), .frame = frame, .wide = fabsf(LSV(shot + SHOT_LENS)[0]), .depth_far = LSV(shot + SHOT_DEPTH)[2], .depth_near = LSV(shot + SHOT_DEPTH)[3]};
    for (u32 k = 0; k < 4; ++k) view.rows[k] = LSV(shot + SHOT_TO_PICTURE + 16 * k);
    return view;
}

static float depth_at(const View *view, float away) { return view->depth_far + view->depth_near / away; }

static Box widened(Box box, float by) {
    for (u32 k = 0; k < 3; ++k) {
        V side = box.sides[k], more = side * all(by / fmaxf(sqrtf(dot3(side, side)), 1e-4f));
        box.corner -= more, box.sides[k] = side + more + more;
    }
    return box;
}

static bool area_of(const Box *box, const View *view, const FarDepth *far, Area *out) {
    *out = (Area){.left = INFINITY, .right = -INFINITY, .top = INFINITY, .bottom = -INFINITY, .near = INFINITY};
    for (u32 at = 0; at < 8; ++at) {
        V place = box->corner;
        for (u32 k = 0; k < 3; ++k)
            if (at >> k & 1) place += box->sides[k];
        float picture[4];
        for (u32 k = 0; k < 4; ++k) picture[k] = dot3(view->rows[k], place) + view->rows[k][3];
        if (!(picture[3] >= NEAR)) return false;
        float x = (1 + picture[0] / picture[3]) / 2 * (float)far->width, y = (1 - picture[1] / picture[3]) / 2 * (float)far->height;
        out->left = fminf(out->left, x), out->right = fmaxf(out->right, x);
        out->top = fminf(out->top, y), out->bottom = fmaxf(out->bottom, y);
        out->near = fminf(out->near, picture[3]);
    }
    return true;
}

static void area_widen(Area *area, float by) { area->left -= by, area->right += by, area->top -= by, area->bottom += by; }

static bool area_known(const Area *area, const FarDepth *far) { return area->left >= 0 && area->top >= 0 && area->right < (float)far->width && area->bottom < (float)far->height; }

static bool area_cut(Area *area, const FarDepth *far) {
    area->left = fmaxf(area->left, 0), area->right = fminf(area->right, (float)far->width - 1);
    area->top = fmaxf(area->top, 0), area->bottom = fminf(area->bottom, (float)far->height - 1);
    return area->left <= area->right && area->top <= area->bottom;
}

static bool may_part(const Area *area, u32 x, u32 y, const FarDepth *far, float slack) {
    const float *cell = &far->depth[y * far->columns + x];
    float most = *cell, least = *cell;
    if (x > (u32)area->left / FAR_CELL) most = fmaxf(most, cell[-1]), least = fminf(least, cell[-1]);
    if (y > (u32)area->top / FAR_CELL) most = fmaxf(most, *(cell - far->columns)), least = fminf(least, *(cell - far->columns));
    return most - least > slack;
}

static Why all_nearer(const Area *area, const View *view, const FarDepth *far, float slack) {
    float own = depth_at(view, area->near), close = depth_at(view, NEAR);
    for (u32 y = (u32)area->top / FAR_CELL; y <= (u32)area->bottom / FAR_CELL; ++y)
        for (u32 x = (u32)area->left / FAR_CELL; x <= (u32)area->right / FAR_CELL; ++x) {
            float depth = far->depth[y * far->columns + x];
            if (!(depth < own)) return OPEN;
            if (!(depth >= close)) return CLOSE;
            if (may_part(area, x, y, far, slack)) return GAP;
        }
    return COVERED;
}

static Why why_seen(Box box, const View *then, const View *now, const FarDepth *far, bool gaps) {
    V way = now->eye - then->eye;
    float moved = sqrtf(dot3(way, way)), pixels = moved * then->wide * (float)far->width / 2;
    bool still = !memcmp(then->rows, now->rows, sizeof then->rows);
    Area area;
    box = widened(box, SPARE);
    if (!(moved <= MOVED_MOST)) return OUTSIDE;
    if (!area_of(&box, then, far, &area)) return BESIDE;
    area_widen(&area, 1 + SHIFT * pixels / NEAR);
    bool whole = still || area_known(&area, far);
    if (!area_cut(&area, far)) return OUTSIDE;
    return whole ? all_nearer(&area, then, far, gaps ? -then->depth_near * GAP_MOST / fmaxf(pixels, 1e-3f) : INFINITY) : EDGE;
}

static bool is_covered(Box box, const View *then, const View *now, const FarDepth *far) { return why_seen(box, then, now, far, true) == COVERED; }

static bool person_covered(const Person *person, const View *then, const View *now, const FarDepth *far) {
    bool any = false;
    for (u32 k = 0; k < person->count; ++k) {
        Box box;
        if (!unseen_box(person->figures[k] + FIGURE_MESH, &box)) continue;
        Why why = why_seen(box, then, now, far, false);
        if (why != COVERED) return ++whys[why], false;
        any = true;
    }
    return any;
}

static u64 sure_of(u64 before, u64 part, u64 mesh) {
    bool hides = known.then && is_covered(box_at(mesh + AXES, part + PART_BOX), known.then, known.now, &known.far);
    return !hides ? 0 : before < PART_SURE ? before + 1 : PART_SURE;
}

static bool part_told(u64 spot) {
    __atomic_fetch_add(&parts_asked, 1, __ATOMIC_RELAXED);
    __atomic_fetch_add(&parts_covered, (spot & SURE_BITS) == PART_SURE, __ATOMIC_RELAXED);
    return (spot & SURE_BITS) == PART_SURE;
}

bool walls_part(u64 part, u64 mesh) {
    if (!known.then) return false;
    u64 name = (part ^ mesh * 0x9E3779B97F4A7C15ull) * 0xBF58476D1CE4E5B9ull, now = clock & FRAMES;
    for (u32 step = 0, at = (u32)(name ^ name >> 32) % SPOTS; step < SPOTS; ++step, at = (at + 1) % SPOTS) {
        u64 have = __atomic_load_n(&spots[at], __ATOMIC_RELAXED), age = now - (have >> FRAME_AT) & FRAMES;
        bool same = have >> NAME_AT == name >> NAME_AT;
        if (same && !age) return (have & SURE_BITS) == PART_SURE;
        if (!same && age < 2) continue;
        u64 made = name >> NAME_AT << NAME_AT | now << FRAME_AT | sure_of(same && age == 1 ? have & SURE_BITS : 0, part, mesh);
        if (__atomic_compare_exchange_n(&spots[at], &have, made, false, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) return part_told(made);
        if (have >> FRAME_AT == made >> FRAME_AT) return (have & SURE_BITS) == PART_SURE;
    }
    return false;
}

static bool depth_found(FarDepth *out) {
    static float kept[FAR_ROWS * FAR_COLUMNS] __attribute__((aligned(16)));
    if (!render_far_found(out)) return false;
    for (u32 y = 0; y < out->rows; ++y) memcpy(kept + y * out->columns, out->depth + y * FAR_COLUMNS, sizeof *kept * out->columns);
    out->depth = kept;
    return true;
}

bool walls_thing(Box box, u32 *sure) {
    bool hides = known.steady && is_covered(box, known.steady, known.now, &known.far);
    *sure = hides ? *sure + 1 : 0;
    ++things_asked, things_covered += *sure >= PART_SURE;
    return *sure >= PART_SURE;
}

static const View *view_kept(u64 number, u32 frame) {
    const View *view = &views[number % VIEWS];
    return view->frame == (u32)number && frame - view->frame < VIEWS ? view : NULL;
}

bool walls_awake(void) { return !rest.asleep; }

static u64 saved_parts(void) { return parts_covered + PERSON_PARTS * covered + things_covered; }

static void rest_wake(u32 frame) { rest.asleep = false, rest.from = frame + WARM, rest.until = rest.from + FIRST_WINDOW, rest.least = WORTH_STAYING; }

static void rest_sleep(const View *now, u32 frame) { rest.asleep = true, rest.from = frame, rest.eye = now->eye, rest.ahead = now->rows[3]; }

static bool view_changed(const View *now) {
    V way = now->eye - rest.eye;
    return dot3(way, way) > WENT * WENT || dot3(now->rows[3], rest.ahead) < TURNED;
}

static bool settings_changed(void) {
    u32 before = rest.settings;
    rest.settings = 1 | (u32)option(SET_COVERED_RESTS) << 1 | (u32)option(SET_SKIP_COVERED_WORLD) << 2 | (u32)option(SET_SKIP_COVERED_THINGS) << 3;
    return rest.settings != before;
}

static void rest_step(const View *now, u32 frame) {
    u32 slept = frame - rest.from;
    rest.slept += rest.asleep;
    if (settings_changed()) return rest_wake(frame);
    if (rest.asleep) {
        if (slept >= REST_MOST || (slept >= REST_LEAST && view_changed(now))) rest_wake(frame);
        return;
    }
    if (frame == rest.from) rest.saved = saved_parts();
    if (frame < rest.until || !option(SET_COVERED_RESTS)) return;
    if (saved_parts() - rest.saved < (u64)rest.least * (rest.until - rest.from)) return rest_sleep(now, frame);
    rest.from = frame, rest.until = frame + WINDOW, rest.least = WORTH_GOING_ON, rest.saved = saved_parts();
}

static bool walls_off(void) {
    bool scene = scripted && clock - __atomic_load_n(&scripted, __ATOMIC_RELAXED) <= SCENE_LASTS, listening = LS8((u64)game_image() + LISTENING);
    off_scene += scene, off_listening += listening;
    return scene || listening;
}

static void report_depth(const View *view, const FarDepth *far) {
    char text[GRID_WIDE * GRID_TALL * 8 + GRID_TALL * 3 + 1];
    u32 end = 0;
    for (u32 y = 0; y < GRID_TALL; ++y) {
        for (u32 x = 0; x < GRID_WIDE; ++x) {
            float depth = far->depth[(2 * y + 1) * far->rows / (2 * GRID_TALL) * far->columns + (2 * x + 1) * far->columns / (2 * GRID_WIDE)];
            end += (u32)snprintf(text + end, sizeof text - end, " %.1f", fminf(view->depth_near / (depth - view->depth_far), 9999));
        }
        if (y + 1 < GRID_TALL) end += (u32)snprintf(text + end, sizeof text - end, " |");
    }
    say("behind walls: metres to the farthest point, rows from the top:%s", text);
}

static void report(u32 frame) {
    if (frame % REPORT_FRAMES || !(asked | parts_asked)) return;
    if (rest.slept) say("behind walls: the search rested in %llu of %u frames", rest.slept, frame);
    if (things_asked) say("behind walls: %llu of %llu still things left out of the picture", things_covered, things_asked);
    if (parts_asked) say("behind walls: %llu of %llu parts of the world left out of the picture", parts_covered, parts_asked);
    say("behind walls: %llu of %llu passers-by left out of the picture, the depth is %.1f frames old, %llu frames without it, %llu frames off for a scene and %llu for listening", covered, asked, asked ? (double)ages / (double)asked : 0, blind, off_scene, off_listening);
    say("behind walls: of the others %llu stand in the open, %llu behind things too near to count, %llu at an edge of the picture, %llu outside it, %llu behind the camera or beside it", whys[OPEN], whys[CLOSE], whys[EDGE], whys[OUTSIDE], whys[BESIDE]);
    if (known.then) report_depth(known.then, &known.far);
}

void walls_look(u64 shot, u32 frame) {
    __atomic_store_n(&clock, frame, __ATOMIC_RELAXED);
    known.then = known.steady = NULL;
    if (!option(SET_SKIP_COVERED)) {
        rest.settings = 0;
        return;
    }
    FarDepth far = {0};
    views[frame % VIEWS] = view_of(shot, frame);
    rest_step(&views[frame % VIEWS], frame);
    const View *seen = walls_awake() && depth_found(&far) ? view_kept(far.number, frame) : NULL, *then = walls_off() ? NULL : seen;
    known.now = &views[frame % VIEWS], known.far = far, known.then = option(SET_SKIP_COVERED_WORLD) ? seen : NULL, known.steady = then;
    blind += !then && walls_awake();
    lock_take(&people_lock);
    for (u32 k = 0; k < PEOPLE; ++k) {
        Person *person = &people[k];
        if (!owners[k] || frame - person->seen > FORGOTTEN) continue;
        person->sure = then && person_covered(person, then, &views[frame % VIEWS], &far) ? person->sure + 1 : 0;
        ++asked, covered += person->sure >= SURE, ages += then ? frame - then->frame : 0;
        for (u32 n = 0; person->sure >= SURE && n < person->count; ++n) unseen_cover(person->figures[n] + FIGURE_MESH);
    }
    lock_give(&people_lock);
    report(frame);
}
