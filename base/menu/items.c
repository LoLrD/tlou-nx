#include "menu.h"

const MenuItem base_items[] = {
    {PAGE_PICTURE, SET_FRAME_LIMIT, {"Frame limit", "Предел кадров"},
     {"The most frames a second. 30 is steadier where the game cannot hold 60.", "Больше этого кадров в секунду не будет. 30 ровнее там, где игра не держит 60."},
     CHOICES({"60", {0}}, {"30", {0}}, {"20", {0}}), false, NULL},
    {PAGE_PICTURE, SET_FRAME_COUNTER, {"Frame counter", "Счётчик кадров"},
     {"Frames a second in the corner of the screen.", "Кадры в секунду в углу экрана."},
     OFF_ON, false, NULL},
};
const u32 base_item_count = sizeof base_items / sizeof *base_items;
