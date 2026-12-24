#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { SCREEN_WIDTH = 1280, SCREEN_HEIGHT = 720 };
enum { PANEL_MENU, PANEL_COUNTER, PANELS };

typedef struct {
    uint32_t x, y, width, height, version;
    const uint32_t *pixels;
} Panel;

const Panel *panel_shown(uint32_t which);

#ifdef __cplusplus
}
#endif
