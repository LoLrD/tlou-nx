#include "../../../base/menu/menu.h"
#include "cloth.h"

const MenuItem game_items[] = {
    {PAGE_PICTURE, SET_SCENE_HEIGHT, {"Resolution", "Разрешение"},
     {"Lines of the picture. Signs and menus stay sharp. Fewer lines are faster.", "Строки картинки. Надписи и меню всегда чёткие. Меньше строк — быстрее."},
     CHOICES({"432", {0}}, {"504", {0}}, {"540", {0}}, {"576", {0}}, {"648", {0}}, {"720", {0}}), false, NULL},
    {PAGE_PICTURE, SET_UPSCALER, {"Stretching", "Растяжение"},
     {"How a smaller picture becomes as large as the screen. MAKO and FSR are sharper, soft is faster.", "Как картинка поменьше становится размером с экран. MAKO и FSR чётче, мягкое быстрее."},
     CHOICES({"0", {"Soft", "Мягкое"}}, {"1", {"FSR Lite", "FSR Lite"}}, {"2", {"FSR", "FSR"}}, {"3", {"MAKO", "MAKO"}}), false, NULL},
    {PAGE_PICTURE, SET_SHADOW_SIZE, {"Shadow size", "Размер теней"},
     {"Smaller shadow maps are faster, their edges are softer and coarser.", "Меньше карта теней — быстрее, но края теней мягче и грубее."},
     CHOICES({"100", {"Full", "Полный"}}, {"75", {"3/4", "3/4"}}, {"50", {"Half", "Половина"}}), true, NULL},
    {PAGE_PICTURE, SET_SHADOW_DISTANCE, {"Shadow distance", "Дальность теней"},
     {"How far the sun and the moon cast shadows. Nearer is faster.", "Как далеко видны тени от солнца и луны. Ближе — быстрее."},
     CHOICES({"100", {"Full", "Полная"}}, {"50", {"Half", "Половина"}}, {"25", {"1/4", "1/4"}}), false, NULL},
    {PAGE_PICTURE, SET_CORNER_SHADE, {"Corner shade", "Тень в углах"},
     {"The soft shade in corners and under things: smaller is faster and a little coarser.", "Мягкая тень в углах и под предметами: меньше — быстрее и чуть грубее."},
     CHOICES({"3", {"Full", "Полная"}}, {"2", {"Normal", "Обычная"}}, {"1", {"Light", "Лёгкая"}}), true, NULL},
    {PAGE_PICTURE, SET_CLOTH, {"Hair and cloth", "Волосы и ткань"},
     {"Longer steps of the physics are faster, hair bends a little less exactly.", "Шаги физики длиннее — быстрее, но волосы гнутся чуть менее точно."},
     CHOICES({"3", {"Full", "Полная"}}, {"2", {"Normal", "Обычная"}}, {"1", {"Light", "Лёгкая"}}), false, cloth_changed},
    {PAGE_PICTURE, SET_FAR_DETAILS, {"Small things far away", "Мелочи вдали"},
     {"How far lamps, wires and litter are drawn. Nearer is faster.", "Как далеко видны фонари, провода и мусор. Ближе — быстрее."},
     CHOICES({"100", {"Full", "Полностью"}}, {"75", {"3/4", "3/4"}}, {"50", {"Half", "Половина"}}), false, NULL},
    {PAGE_PICTURE, SET_MOTION_BLUR, {"Motion blur", "Размытие движения"},
     {"Smears what moves fast. Without it the game is faster.", "Смазывает то, что быстро движется. Без него быстрее."},
     OFF_ON, false, NULL},
    {PAGE_PICTURE, SET_FOOT_RAYS, {"Exact feet", "Точные ступни"},
     {"On: as on the PS4. Off: faster, the feet of people follow a simpler ground.", "Вкл.: как на PS4. Выкл.: быстрее, ступни людей стоят на упрощённой земле."},
     OFF_ON, false, NULL},
};
const u32 game_item_count = sizeof game_items / sizeof *game_items;
