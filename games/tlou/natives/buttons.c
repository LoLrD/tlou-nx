#include "runtime.h"

enum { GAME_INFO = 0x156A488, ACCEPTS_BY_CIRCLE = 0x31D0, MENU = 0x158D680, MENU_ACCEPTS_BY_CROSS = 0x143C };

void game_accepts_by_circle(bool circle) {
    u64 image = (u64)game_image(), info = LS64(image + GAME_INFO);
    if (!info) return;
    SS8(info + ACCEPTS_BY_CIRCLE, circle);
    SS32(image + MENU + MENU_ACCEPTS_BY_CROSS, !circle);
}
