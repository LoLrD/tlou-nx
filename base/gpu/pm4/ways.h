#pragma once

#include <algorithm>

#include "../../runtime/worked.h"
#include "settings.h"

constexpr u32 ROOMY_STEP = 32, ROOMY_STEPS = 4;

struct Ways {
    bool far, fills, shadows, waits, cache, images, compute, pixels, skins, sooner, cloth, direct, ahead, swaps, filled, cleared, lends, looks, same, exact;
    u32 narrow, roomy;
};

inline Ways ways;

inline void ways_read(void) {
    ways = {
        .far = option(SET_SKIP_FAR) != 0,
        .fills = option(SET_SKIP_FILLS) != 0,
        .shadows = option(SET_PLAIN_SHADOWS) != 0,
        .waits = option(SET_LIGHT_WAITS) != 0,
        .cache = option(SET_LIGHT_CACHE) != 0,
        .images = option(SET_KEEP_IMAGES) != 0,
        .compute = option(SET_FAST_COMPUTE) != 0,
        .pixels = option(SET_FAST_PIXELS) != 0,
        .skins = option(SET_LATE_SKINNING) != 0,
        .sooner = option(SET_LATE_SOONER) != 0,
        .cloth = option(SET_LATE_CLOTH) != 0,
        .direct = option(SET_SKIP_LAST_COPY) != 0,
        .ahead = option(SET_FETCH_AHEAD) != 0,
        .swaps = option(SET_SWAP_COPIES) != 0,
        .filled = option(SET_SKIP_FILLED_COPIES) != 0,
        .cleared = option(SET_SKIP_CLEARED_LOADS) != 0,
        .lends = option(SET_LEND_DEPTH) != 0,
        .looks = option(SET_SHORT_LOOKS) != 0,
        .same = option(SET_SAME_STATE) != 0,
        .exact = option(SET_EXACT_WAITS) != 0,
        .narrow = (u32)option(SET_NARROW_WAITS),
        .roomy = std::min((u32)option(SET_FETCH_REGISTERS) / ROOMY_STEP, ROOMY_STEPS),
    };
}
