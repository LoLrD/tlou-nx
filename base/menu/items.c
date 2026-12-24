#include "menu.h"

const MenuItem base_items[] = {
    {PAGE_GAME, SET_GAME_LANGUAGE, {"Language", "Язык"},
     {"Text, subtitles and speech. Counts more than the language chosen in the settings of the game itself.", "Текст, субтитры и озвучка. Важнее языка, выбранного в настройках самой игры."},
     game_languages, true, NULL},
    {PAGE_GAME, SET_BUTTONS, {"Buttons", "Кнопки"},
     {"Nintendo: A confirms, B goes back, hints show the buttons of the console. PS4: by place, the bottom button confirms, signs of the PS4.",
      "Nintendo: A подтверждает, B возвращает, в подсказках кнопки консоли. PS4: по месту, подтверждает нижняя, в подсказках знаки PS4."},
     CHOICES({"nintendo", {"Nintendo", "Nintendo"}}, {"ps4", {"PS4", "PS4"}}), false, icons_changed},
    {PAGE_PICTURE, SET_FRAME_LIMIT, {"Frame limit", "Предел кадров"},
     {"The most frames a second. 30 is steadier where the game cannot hold 60.", "Больше этого кадров в секунду не будет. 30 ровнее там, где игра не держит 60."},
     CHOICES({"60", {0}}, {"30", {0}}, {"20", {0}}), false, NULL},
    {PAGE_PICTURE, SET_ANISOTROPY, {"Textures at an angle", "Текстуры под углом"},
     {"How sharp floors and walls stay in the distance. More is slower.", "Насколько чёткими остаются пол и стены вдали. Чем больше, тем медленнее."},
     CHOICES({"1", {0}}, {"2", {0}}, {"4", {0}}, {"8", {0}}), true, NULL},
    {PAGE_PICTURE, SET_FRAME_COUNTER, {"Frame counter", "Счётчик кадров"},
     {"Frames a second in the corner of the screen.", "Кадры в секунду в углу экрана."},
     OFF_ON, false, NULL},
};
const u32 base_item_count = sizeof base_items / sizeof *base_items;
