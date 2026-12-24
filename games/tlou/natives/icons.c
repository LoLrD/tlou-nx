#include "../../../base/menu/icons.h"

static const IconCell cells[] = {
    {ICON_CIRCLE, 150, 75, 64, 64}, {ICON_SQUARE, 0, 150, 64, 64}, {ICON_TRIANGLE, 64, 150, 64, 64}, {ICON_CROSS, 128, 150, 64, 64},   {ICON_OPTIONS, 192, 139, 64, 64},
    {ICON_R1, 0, 440, 55, 43},      {ICON_L1, 55, 440, 55, 43},    {ICON_R2, 170, 272, 56, 55},     {ICON_L2, 0, 330, 56, 55},        {ICON_TOUCHPAD, 56, 385, 84, 53},
};

const IconAtlas game_icons = {256, 512, sizeof cells / sizeof *cells, 0x7a48e34c672644eaull, cells};
