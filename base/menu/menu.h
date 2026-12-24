#pragma once

#include "panel.h"
#include "runtime.h"

typedef struct {
    const char *english, *russian;
} Words;

typedef struct {
    const char *value;
    Words name;
} Choice;

typedef enum { PAGE_GAME, PAGE_PICTURE, PAGES } Page;

typedef struct {
    Page page;
    Setting setting;
    Words name, about;
    const Choice *choices;
    bool restart;
    void (*changed)(void);
} MenuItem;

#define CHOICES(...) (const Choice[]) { __VA_ARGS__, {0} }
#define LANGUAGE_OF_CONSOLE {"auto", {"Same as the console", "Как в консоли"}}
#define OFF_ON CHOICES({"0", {"Off", "Выкл."}}, {"1", {"On", "Вкл."}})

extern const MenuItem base_items[], game_items[];
extern const Choice game_languages[];
extern const u32 base_item_count, game_item_count;

void menu_frame(void);
void icons_changed(void);
bool menu_takes(u32 buttons, const u8 *stick);
void panel_drawn(Panel *panel, u64 began);
const Panel *counter_panel(void);
void counter_frame(void);
