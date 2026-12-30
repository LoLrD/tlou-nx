#pragma once

#include "paint.h"

void stretch_start(void);
bool stretch_images(Image *from, Image *to);
void stretch(u32 kind, u32 from, u32 width, u32 height, PaintTarget to);
void gamma_start(void);
void gamma_paint(float gamma, u32 from, float wide, float high, PaintTarget to);
void gamma_stretch(float gamma, u32 kind, u32 from, u32 width, u32 height, PaintTarget to);
