#include "../../../base/runtime/worked.h"
#include "passes.h"

#include <string.h>

enum { GAME_STATE = 0x1524A70 + 0x18, GAME_FRAME = 0x28, FRAME_TOOK = 0xA8, ASKED = 64, ALMOST_WHOLE = 0x3F7FFFFF, TOLD = 40 };
enum { SCENE_OWNER = 0x08, SCENE_LAYER = 0x18, SCENE_ABOUT = 0x38, SCENE_ASKED = 0x150, ABOUT_NEAR = 0x14 };
enum { LINK_ONE = 0x08, HANDLE_NUMBER = 0x08, OWNER_NAME = 0x30, NUMBER = 0x8C, OWNER_FIGURE = 0x150, PLAYED_PHASE = 0x158 };
enum { TRACKS = 0xD0, SCRIPT_PLACE = 0x48, PLACE_NAME = 0x20 };

static const float GONE = -1;

GuestFn f_0774510, f_0817220, f_075daa0, f_075db90_original, f_075fea0_original, f_0817e10_original, f_09bb970_original, f_09bdbe0_original, f_09fa100, f_09fbd50, f_0a7d160;

static const V none;
static struct {
    u32 who, what, first, last;
} asked[ASKED];
static u32 asked_lock, overrun_at;
static u32 told, told_of[TOLD];

static u64 state(void) { return LS64((u64)game_image() + GAME_STATE); }

static u32 frame_now(void) { return LS32(state() + GAME_FRAME); }

static void asks(u32 who, u32 what) {
    u32 now = frame_now(), at = 0;
    lock_take(&asked_lock);
    for (u32 k = 0; k < ASKED; ++k) {
        if (asked[k].who == who && asked[k].what == what) {
            at = k;
            break;
        }
        if (asked[k].last < asked[at].last) at = k;
    }
    bool same = asked[at].who == who && asked[at].what == what && now - asked[at].last <= 1;
    asked[at].who = who, asked[at].what = what, asked[at].first = same ? asked[at].first : now, asked[at].last = now;
    lock_give(&asked_lock);
}

static bool asked_new(u32 who) {
    u32 now = frame_now(), found = 0;
    lock_take(&asked_lock);
    for (u32 k = 0; k < ASKED; ++k) found |= asked[k].who == who && asked[k].first == now;
    lock_give(&asked_lock);
    return found;
}

static bool tells(u32 what) {
    u32 count = __atomic_load_n(&told, __ATOMIC_RELAXED);
    for (u32 k = 0; k < count && k < TOLD; ++k)
        if (__atomic_load_n(&told_of[k], __ATOMIC_RELAXED) == what) return false;
    u32 at = __atomic_fetch_add(&told, 1, __ATOMIC_RELAXED);
    if (at < TOLD) __atomic_store_n(&told_of[at], what, __ATOMIC_RELAXED);
    return at < TOLD;
}

static double frame_ms(void) { return (double)*(const float *)(state() + FRAME_TOOK) * 1000; }

static u64 held(u64 handle) {
    u64 link = LS64(handle), one = link ? LS64(link + LINK_ONE) : 0;
    return one && LS32(one + NUMBER) == LS32(handle + HANDLE_NUMBER) ? one : 0;
}

static const char *name_of(u64 owner, u64 rsp, Thread *c) {
    return (const char *)((GuestFn *)LS64(LS64(owner) + OWNER_NAME))(owner, 0, 0, 0, 0, 0, rsp, c, none, none, none, none, none, none, none, none).rax;
}

static const char *script_of(u64 rsp, Thread *c) {
    u64 now = f_0a7d160(0, 0, 0, 0, 0, 0, rsp, c, none, none, none, none, none, none, none, none).rax;
    const char *name = now ? name_of(now, rsp, c) : "none";
    if (strcmp(name, "SsTrackGroupProcess")) return name;
    u64 script = f_0774510(now + TRACKS, 0, 0, 0, 0, 0, rsp, c, none, none, none, none, none, none, none, none).rax, place = script ? LS64(script + SCRIPT_PLACE) : 0;
    return place ? (const char *)LS64(place + PLACE_NAME) : name;
}

static bool there(u64 list, u64 rsp, Thread *c) { return f_0817220(1, list, 0, 0, 0, 0, rsp, c, none, none, none, none, none, none, none, none).rax; }

static float phase_of(u64 scene, u64 owner, u64 rsp, Thread *c) {
    u64 figure = LS64(owner + OWNER_FIGURE);
    u64 layer = figure ? f_09fa100(figure, LS32(scene + SCENE_LAYER), 0, 0, 0, 0, rsp, c, none, none, none, none, none, none, none, none).rax : 0;
    u64 played = layer ? f_09fbd50(layer, 0, 0, 0, 0, 0, rsp, c, none, none, none, none, none, none, none, none).rax : 0;
    return played ? *(const float *)(played + PLAYED_PHASE) : GONE;
}

GUEST Ret f_075db90(u64 scene, u64 rsi, u64 rdx, u64 rcx, u64 r8, u64 r9, u64 rsp, Thread *c, V x0, V x1, V x2, V x3, V x4, V x5, V x6, V x7) {
    u64 owner = held(scene + SCENE_OWNER);
    Ret goes_on = f_075db90_original(scene, rsi, rdx, rcx, r8, r9, rsp, c, x0, x1, x2, x3, x4, x5, x6, x7);
    if ((u8)goes_on.rax || !owner || !LS32(scene + SCENE_ASKED)) return goes_on;
    float phase = phase_of(scene, owner, rsp, c);
    u64 about = ((GuestFn *)LS64(LS64(scene) + SCENE_ABOUT))(scene, rsi, rdx, rcx, r8, r9, rsp, c, x0, x1, x2, x3, x4, x5, x6, x7).rax;
    if (phase >= 1 && *(const float *)(about + ABOUT_NEAR) > 0) __atomic_store_n(&overrun_at, frame_now(), __ATOMIC_RELAXED);
    if (phase == GONE && tells(LS32(scene + SCENE_ASKED))) say("scene lost: %s has no animation %08x any more, a frame of %.0f ms", name_of(owner, rsp, c), LS32(scene + SCENE_ASKED), frame_ms());
    return goes_on;
}

GUEST Ret f_075fea0(u64 scene, u64 rsi, u64 rdx, u64 rcx, u64 r8, u64 r9, u64 rsp, Thread *c, V x0, V x1, V x2, V x3, V x4, V x5, V x6, V x7) {
    u64 owner = held(scene + SCENE_OWNER);
    if (owner && (u8)f_075daa0(scene, 0, 0, 0, 0, 0, rsp, c, none, none, none, none, none, none, none, none).rax && tells(LS32(scene + SCENE_ASKED)))
        say("scene lost: %s left the animation %08x at %.3f of it, a frame of %.0f ms", name_of(owner, rsp, c), LS32(scene + SCENE_ASKED), (double)phase_of(scene, owner, rsp, c), frame_ms());
    return f_075fea0_original(scene, rsi, rdx, rcx, r8, r9, rsp, c, x0, x1, x2, x3, x4, x5, x6, x7);
}

GUEST Ret f_0817e10(u64 count, u64 list, u64 rdx, u64 rcx, u64 r8, u64 r9, u64 rsp, Thread *c, V x0, V x1, V x2, V x3, V x4, V x5, V x6, V x7) {
    Ret made = f_0817e10_original(count, list, rdx, rcx, r8, r9, rsp, c, x0, x1, x2, x3, x4, x5, x6, x7);
    if (!made.rax && !there(list, rsp, c) && tells(LS32(list))) say("scene lost: %08x was not made, a frame of %.0f ms, script %s", LS32(list), frame_ms(), script_of(rsp, c));
    return made;
}

GUEST Ret f_09bb970(u64 count, u64 list, u64 rdx, u64 rcx, u64 r8, u64 r9, u64 rsp, Thread *c, V x0, V x1, V x2, V x3, V x4, V x5, V x6, V x7) {
    u32 who = LS32(list), what = count > 1 ? LS32(list + 8) : 0;
    asks(who, what);
    Ret plays = f_09bb970_original(count, list, rdx, rcx, r8, r9, rsp, c, x0, x1, x2, x3, x4, x5, x6, x7);
    bool found = there(list, rsp, c);
    if ((!(u32)plays.rax || !found) && tells(what)) say("scene lost: the animation %08x of %08x did not start, %s, a frame of %.0f ms, script %s", what, who, found ? "the game refused" : "there is no such one", frame_ms(), script_of(rsp, c));
    return plays;
}

GUEST Ret f_09bdbe0(u64 count, u64 list, u64 rdx, u64 rcx, u64 r8, u64 r9, u64 rsp, Thread *c, V x0, V x1, V x2, V x3, V x4, V x5, V x6, V x7) {
    u32 who = LS32(list);
    Ret phase = f_09bdbe0_original(count, list, rdx, rcx, r8, r9, rsp, c, x0, x1, x2, x3, x4, x5, x6, x7);
    bool of_the_last = phase.x0[0] >= 1 && __atomic_load_n(&overrun_at, __ATOMIC_RELAXED) == frame_now() && asked_new(who);
    if (key_did(SET_WHOLE_SCENES, of_the_last && option(SET_WHOLE_SCENES))) phase.rax = ALMOST_WHOLE;
    return phase;
}
