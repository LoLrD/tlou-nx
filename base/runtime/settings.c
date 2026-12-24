#include "runtime.h"

#include <stdlib.h>

static const struct {
    const char *name, *value;
} settings[] = {
#define X(name, value, about) {#name, value},
    SETTINGS(X)
#undef X
};

static const char *setting_given(Setting setting) {
    const char *text = getenv(settings[setting].name);
    return text && *text ? text : NULL;
}

static const char *setting_usual(Setting setting) {
    for (u32 k = 0; k < game_setting_count; ++k)
        if (game_settings[k].setting == setting) return game_settings[k].value;
    return settings[setting].value;
}

const char *option_text(Setting setting) {
    const char *text = setting_given(setting);
    if (!text) text = setting_usual(setting);
    return *text ? text : NULL;
}

uint64_t option(Setting setting) {
    const char *text = option_text(setting);
    return text ? strtoull(text, NULL, 0) : 0;
}

void settings_print(void) {
    for (Setting k = 0; k < SETTING_COUNT; ++k)
        if (setting_given(k)) say("setting %s = %.200s", settings[k].name, setting_given(k));
}
