#include "../../../base/menu/icons.h"

#define SIDE 128
#define WHOLE(icon) (const IconCell[]){{icon, 0, 0, SIDE, SIDE}}
#define HINT(icon, colour, cover) \
    {colour, WHOLE(icon), 1, SIDE, SIDE, PAINT_COLOUR, 1.75f, true}, {cover, WHOLE(icon), 1, SIDE, SIDE, PAINT_COVER, 1.75f, true}

static const IconCell menu[] = {
    {ICON_CIRCLE, 150, 75, 64, 64}, {ICON_SQUARE, 0, 150, 64, 64}, {ICON_TRIANGLE, 64, 150, 64, 64}, {ICON_CROSS, 128, 150, 64, 64},   {ICON_OPTIONS, 192, 139, 64, 64},
    {ICON_R1, 0, 440, 55, 43},      {ICON_L1, 55, 440, 55, 43},    {ICON_R2, 170, 272, 56, 55},     {ICON_L2, 0, 330, 56, 55},        {ICON_TOUCHPAD, 56, 385, 84, 53},
};

const IconPicture game_icons[] = {
    {0x7a48e34c672644eaull, menu, sizeof menu / sizeof *menu, 256, 512, PAINT_PLAIN, 1, false},
    HINT(ICON_TRIANGLE, 0xb94f4a8d250484b5ull, 0x7e89f40b007e770dull),
    HINT(ICON_SQUARE, 0x2144a7e5723595fbull, 0x44793a7126e299eaull),
    HINT(ICON_CIRCLE, 0xba058d48b948ef9eull, 0xdbb43284a5d0e779ull),
    HINT(ICON_CROSS, 0xeda39adfd1fc0e9eull, 0x2d3e6e75e367b0baull),
    HINT(ICON_L1, 0xd0474c5e7e5533feull, 0x5fa0d240b1e7d415ull),
    HINT(ICON_R1, 0x76a9655981d6e025ull, 0x4e132e9bb4409e4aull),
    HINT(ICON_L2, 0xeae0a3ad34d9c00full, 0x9d00219fce6003ddull),
    HINT(ICON_R2, 0x5a0a44878dfee135ull, 0xfb4d0cc42c29fbb0ull),
};
const uint32_t game_icon_count = sizeof game_icons / sizeof *game_icons;
