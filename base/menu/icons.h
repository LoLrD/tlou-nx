#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { ICON_CROSS, ICON_CIRCLE, ICON_SQUARE, ICON_TRIANGLE, ICON_L1, ICON_R1, ICON_L2, ICON_R2, ICON_OPTIONS, ICON_TOUCHPAD } Icon;

typedef struct {
    Icon icon;
    uint16_t x, y, width, height;
} IconCell;

typedef struct {
    uint32_t width, height, cell_count;
    uint64_t print;
    const IconCell *cells;
} IconAtlas;

extern const IconAtlas game_icons;

#ifdef __cplusplus
}
#endif
