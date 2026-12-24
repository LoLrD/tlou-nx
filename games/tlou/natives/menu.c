#include "../../../base/menu/menu.h"
#include "cloth.h"

const Choice game_languages[] = {LANGUAGE_OF_CONSOLE, {"8", {"Русский", "Русский"}}, {"1", {"English", "English"}}, {0}};

const MenuItem game_items[] = {
    {PAGE_PICTURE, SET_SHADOW_SIZE, {"Shadow size", "Размер теней"},
     {"Smaller shadow maps are faster, their edges are softer and coarser.", "Меньше карта теней — быстрее, но края теней мягче и грубее."},
     CHOICES({"100", {"Full", "Полный"}}, {"75", {"3/4", "3/4"}}, {"50", {"Half", "Половина"}}), true, NULL},
    {PAGE_PICTURE, SET_CORNER_SHADE, {"Corner shade", "Тень в углах"},
     {"The soft shade in corners and under things: smaller is faster and a little coarser.", "Мягкая тень в углах и под предметами: меньше — быстрее и чуть грубее."},
     CHOICES({"3", {"Full", "Полная"}}, {"2", {"Normal", "Обычная"}}, {"1", {"Light", "Лёгкая"}}), true, NULL},
    {PAGE_PICTURE, SET_CLOTH, {"Hair and cloth", "Волосы и ткань"},
     {"Longer steps of the physics are faster, hair bends a little less exactly.", "Шаги физики длиннее — быстрее, но волосы гнутся чуть менее точно."},
     CHOICES({"3", {"Full", "Полная"}}, {"2", {"Normal", "Обычная"}}, {"1", {"Light", "Лёгкая"}}), false, cloth_changed},
};
const u32 game_item_count = sizeof game_items / sizeof *game_items;
