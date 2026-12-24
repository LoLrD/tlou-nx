#include "../../../base/menu/menu.h"

const MenuItem game_items[] = {
    {PAGE_PICTURE, SET_SHADOW_SIZE, {"Shadow size", "Размер теней"},
     {"Smaller shadow maps are faster, their edges are softer and coarser.", "Меньше карта теней — быстрее, но края теней мягче и грубее."},
     CHOICES({"100", {"Full", "Полный"}}, {"75", {"3/4", "3/4"}}, {"50", {"Half", "Половина"}}), true, NULL},
};
const u32 game_item_count = sizeof game_items / sizeof *game_items;
