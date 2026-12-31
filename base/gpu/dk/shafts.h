#pragma once

#include "draw.h"

struct ShaftAgain {
    Stage stage;
    Bound bound;
    u32 groups[4];
};

void shaft_counted(const Stage &stage, const Bound &bound, const u32 *groups);
void shaft_before_draw(const Stage &stage, const Bound &bound);
const ShaftAgain *shaft_after_draw(void);
void shaft_counted_again(void);
void shaft_frame(void);
