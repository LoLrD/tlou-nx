#include "stance.h"

#include "../gpu/pm4/pm4.h"
#include "../gpu/pm4/render.h"
#include "measure.h"

enum { FRAMES = 10, ALIKE = 50 };

static const u64 SECOND = 1000000000, PRESS_AGAIN = 2 * SECOND, GIVE_UP = 120 * SECOND;

static struct {
    u64 time, draws, drawn;
    u32 still, alike, going;
} world;
static u64 asked_at, pressed_at;
static u32 presses;

void stance_frame(void) {
    u64 time = measure_game_time(), draws = gpu_draws(), drawn = draws - world.draws;
    u64 change = drawn > world.drawn ? drawn - world.drawn : world.drawn - drawn;
    world.still = time == world.time ? world.still + 1 : 0;
    world.alike = change * ALIKE <= drawn ? world.alike + 1 : 0;
    world.going = world.still >= FRAMES ? 0 : world.going + !world.still;
    world.time = time, world.draws = draws, world.drawn = drawn;
}

static bool stands(void) { return world.still >= FRAMES && world.alike >= FRAMES; }
static bool goes(void) { return world.going >= FRAMES; }

void stance_ask(void) { asked_at = pressed_at = presses = 0; }

static void press(u64 now) {
    pressed_at = now, ++presses;
    say("MEASURE presses the button of the pause, time %u", presses);
    input_part("pause");
}

StanceStep stance_step(Stance wanted, u64 now) {
    if (!asked_at) asked_at = now;
    if (wanted == ANY_WORLD || (wanted == WORLD_STANDS && presses && stands()) || (wanted == WORLD_GOES && goes())) return STANCE_REACHED;
    if (now - asked_at >= GIVE_UP) return STANCE_FAILED;
    bool opposite = wanted == WORLD_STANDS ? goes() : stands();
    if (opposite && now - pressed_at >= PRESS_AGAIN) press(now);
    return STANCE_WAITS;
}

bool stance_lost(Stance wanted) { return (wanted == WORLD_STANDS && goes()) || (wanted == WORLD_GOES && stands()); }
