#include "canvas.h"
#include "notice.h"

enum { LEFT = 140, TOP = 130, WIDTH = 1000, TITLE = 44, TEXT = 30, AFTER_TITLE = 56, BETWEEN = 44 };

static const u32 BACK = 0xFF1C1814, BRIGHT = 0xFFFFFFFF, CALM = 0xFFC8C4BE;

static const struct {
    const char *title, *reason, *advice;
} notices[] = {
    {"Not enough memory", "The game was started from the album. Programs get little memory there and the game does not fit.",
     "Start it from its own icon, or hold R while opening any game and choose this port in the menu that comes up. Press A to go back."},
    {"Не хватает памяти", "Игра запущена из альбома. Там программам дают мало памяти, и игра в неё не помещается.",
     "Запустите её с собственного значка или откройте любую игру, удерживая R, и выберите этот порт в появившемся меню. Нажмите A, чтобы вернуться."},
};

void notice_draw(u32 *pixels, u32 width, u32 height) {
    const Canvas canvas = {pixels, width, height};
    u32 at = TOP;
    canvas_fill(&canvas, 0, 0, width, height, BACK);
    for (u32 k = 0; k < sizeof notices / sizeof *notices; ++k) {
        canvas_text(&canvas, LEFT, at, TITLE, BRIGHT, notices[k].title);
        at = canvas_lines(&canvas, LEFT, at + AFTER_TITLE, WIDTH, TEXT, CALM, notices[k].reason);
        at = canvas_lines(&canvas, LEFT, at, WIDTH, TEXT, BRIGHT, notices[k].advice) + BETWEEN;
    }
}
