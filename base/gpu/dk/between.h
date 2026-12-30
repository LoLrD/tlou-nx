#pragma once

#include "dk.h"

struct Swap {
    DkSwapchain chain;
    const DkImage *images;
    u32 count;
};

void between_start(const Swap &swap);
bool between_on(void);
void between_scene(Image *scene);
const DkImage *between_open(void);
void between_make(void);
void between_hand(u32 width, u32 height);
