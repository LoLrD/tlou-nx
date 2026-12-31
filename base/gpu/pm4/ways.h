#pragma once

#include "../../runtime/worked.h"
#include "settings.h"

struct Ways {
    bool compute, skins, sooner, exact;
};

inline Ways ways;

inline void ways_read(void) {
    ways = {
        .compute = option(SET_FAST_COMPUTE) != 0,
        .skins = option(SET_LATE_SKINNING) != 0,
        .sooner = option(SET_LATE_SOONER) != 0,
        .exact = option(SET_EXACT_WAITS) != 0,
    };
}
