#include "shade.h"

#include <math.h>

enum { SUN_PASS = 6, LAMP_PASS = 7, SUN_VIEW = 1, FREEZE_CASCADES = 0x152618B, REPORT_FRAMES = 600 };
enum { SCENE_VIEW = 0x40, VIEW_SHOT = 0x30, SHOT_EYE = 0x240, JUMP = 2 };
enum { TARGETS = 0x17A1290, TARGET_ROW = 0x50, TARGET_SURFACE = 0x4898, FIRST_SUN = 0x3A, FIRST_LAMP = 0x3D, LAST_LAMP = 0x43 };
enum { JOB_WINDOW = 0x30, WINDOW_SCENE = 0x28, LAMPS = 0x4D10, LAMP_ROW = 0x420, LAMP_PLACE = 0x00, LAMP_AXES = 0x20, LAMP_CONE = 0x58, LAMP_KIND = 0x60, LAMP_MAP = 0x62, LAMP_REACH = 0x74, SHAPE = 0x0F, BEAM = 1, BEAM_START = 0x400, MAPPED = 0x70, ONE_SIDE = 0x10, ALL_SIDES = 0x20 };

typedef struct {
    bool rests;
    u32 drawn;
    u64 rested;
} Half;

GuestFn f_0a94e50_original, f_0b30fa0_original, f_0a8a900;

static Half sun, lamps;
static u32 frame = 1;

static u64 image(u64 at) { return (u64)game_image() + at; }

static void half_choose(Half *half, bool same) {
    half->rests = option(SET_LATE_SHADOWS) && same && half->drawn == frame - 1;
    half->rested += half->rests;
}

static bool camera_stays(u64 scene) {
    static float last[3];
    const float *eye = (const float *)(LS64(LS64(scene + SCENE_VIEW) + VIEW_SHOT) + SHOT_EYE);
    bool stays = true;
    for (u32 k = 0; k < 3; ++k) stays &= fabsf(eye[k] - last[k]) < JUMP, last[k] = eye[k];
    return stays;
}

static void report(void) {
    if (frame % REPORT_FRAMES || !(sun.rested | lamps.rested)) return;
    say("late shadows: the sun rested in %llu and the lamps in %llu of %u frames", sun.rested, lamps.rested, frame);
}

void shade_frame(u64 scene) {
    ++frame;
    half_choose(&sun, camera_stays(scene));
    *(u8 *)image(FREEZE_CASCADES) = sun.rests;
    lamps.rests = false;
    report();
}

static bool resting(Half *half) {
    if (!half->rests) half->drawn = frame;
    return half->rests;
}

bool shade_rests(u32 pass, u32 view) { return pass == SUN_PASS && view == SUN_VIEW ? resting(&sun) : pass == LAMP_PASS && resting(&lamps); }

static u64 mix(u64 hash, u64 value) {
    hash = (hash ^ value) * 0x9E3779B97F4A7C15ull;
    return hash ^ hash >> 29;
}

static u64 lamps_look(u64 list) {
    u64 look = 0;
    for (u32 k = 0; k < LS32(list); ++k) {
        u64 lamp = LS64(LS64(list + LAMP_ROW) + 8 * k);
        u32 flags = LS16(lamp + LAMP_KIND), mapped = flags & MAPPED, kind = flags & (SHAPE | MAPPED | ((flags & SHAPE) == BEAM ? BEAM_START : 0));
        if (mapped != ONE_SIDE && mapped != ALL_SIDES) continue;
        look = mix(mix(look, kind << 8 | LS8(lamp + LAMP_MAP)), LS64(lamp + LAMP_PLACE));
        look = mix(mix(look, LS32(lamp + LAMP_PLACE + 8)), LS64(lamp + LAMP_CONE));
        for (u32 at = 0; at < 32; at += 8) look = mix(look, LS64(lamp + LAMP_AXES + at));
        look = mix(look, LS32(lamp + LAMP_REACH));
    }
    return look;
}

static void lamps_choose(u64 window) {
    static u64 last;
    u64 look = lamps_look(LS64(window + WINDOW_SCENE) + LAMPS);
    half_choose(&lamps, look == last);
    last = look;
}

GUEST Ret f_0a94e50(u64 work, u64 job, u64 rdx, u64 rcx, u64 r8, u64 r9, u64 rsp, Thread *c, V x0, V x1, V x2, V x3, V x4, V x5, V x6, V x7) {
    if (work == (u64)&f_0a8a900) lamps_choose(LS64(job + JOB_WINDOW));
    return f_0a94e50_original(work, job, rdx, rcx, r8, r9, rsp, c, x0, x1, x2, x3, x4, x5, x6, x7);
}

static bool kept(u64 surface) {
    for (u32 k = sun.rests ? FIRST_SUN : FIRST_LAMP; k < (lamps.rests ? LAST_LAMP + 1 : FIRST_LAMP); ++k) {
        u64 target = LS64(image(TARGETS) + k * TARGET_ROW + TARGET_SURFACE);
        if (target && LS64(target + 0x10) == surface) return true;
    }
    return false;
}

GUEST Ret f_0b30fa0(u64 commands, u64 surface, u64 rdx, u64 rcx, u64 r8, u64 r9, u64 rsp, Thread *c, V x0, V x1, V x2, V x3, V x4, V x5, V x6, V x7) {
    if ((sun.rests || lamps.rests) && kept(surface)) return (Ret){0};
    return f_0b30fa0_original(commands, surface, rdx, rcx, r8, r9, rsp, c, x0, x1, x2, x3, x4, x5, x6, x7);
}
