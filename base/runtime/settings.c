#include "runtime.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "toml.h"

enum { KEY = 32, VALUE = 4096 };

typedef enum { SECTION_GAME, SECTION_PICTURE, SECTION_SYSTEM, SECTION_DEBUG, SECTION_MAC, SECTIONS } Section;
typedef enum { KIND_NUMBER, KIND_SWITCH, KIND_TEXT } Kind;

#if HOST_MAC
enum { SECTIONS_HERE = SECTIONS };
#else
enum { SECTIONS_HERE = SECTION_MAC };
#endif

static const struct {
    Section section;
    const char *name;
    Kind kind;
    const char *value, *about;
} settings[] = {
#define X(section, name, kind, value, about) {SECTION_##section, #name, KIND_##kind, value, about},
    SETTINGS(X)
#undef X
};
static const char *const sections[SECTIONS] = {"game", "picture", "system", "debug", "mac"};

static struct {
    const char *value;
    bool from_environment;
} chosen[SETTING_COUNT];

static const char *setting_usual(Setting setting) {
    for (u32 k = 0; k < game_setting_count; ++k)
        if (game_settings[k].setting == setting) return game_settings[k].value;
    return settings[setting].value;
}

static const char *key_of(Setting setting, char *out) {
    const char *name = settings[setting].name;
    size_t size = strlen(name);
    for (size_t k = 0; k <= size; ++k) out[k] = (char)tolower((u8)name[k]);
    return out;
}

static const char *written(Setting setting, const char *value, char *out) {
    Kind kind = settings[setting].kind;
    if (kind == KIND_TEXT) snprintf(out, VALUE, "\"%s\"", value);
    else snprintf(out, VALUE, "%s", kind == KIND_NUMBER ? value : strtoull(value, NULL, 0) ? "true" : "false");
    return out;
}

static char *file_text(const char *path) {
    char fresh[1024];
    char *text = toml_read(path);
    snprintf(fresh, sizeof fresh, "%s.new", path);
    if (!text && !rename(fresh, path)) text = toml_read(path);
    return text ?: strdup("# Settings of " GAME_NAME ", read when it starts. Its menu changes only its own lines. Delete the file to get the usual ones back.\n");
}

static char *setting_add(char *text, Setting setting, const char *value) {
    char key[KEY], line[VALUE];
    return toml_add(text, sections[settings[setting].section], settings[setting].about, key_of(setting, key), written(setting, value, line));
}

static char *setting_read(char *text, Setting setting) {
    char key[KEY], value[VALUE];
    if (!toml_find(text, key_of(setting, key), value, sizeof value)) return setting_add(text, setting, setting_usual(setting));
    if (!chosen[setting].from_environment) chosen[setting].value = strdup(value);
    return text;
}

void settings_start(void) {
    for (Setting k = 0; k < SETTING_COUNT; ++k) {
        chosen[k].value = getenv(settings[k].name);
        chosen[k].from_environment = chosen[k].value;
    }
    const char *path = host_settings_file();
    char *text = file_text(path);
    size_t before = strlen(text);
    for (Setting k = 0; k < SETTING_COUNT; ++k)
        if (settings[k].section < SECTIONS_HERE) text = setting_read(text, k);
    if (strlen(text) != before && !toml_write(path, text)) say("%s was not written", path);
    free(text);
}

void setting_set(Setting setting, const char *value) {
    char key[KEY], line[VALUE];
    const char *path = host_settings_file();
    __atomic_store_n(&chosen[setting].value, value, __ATOMIC_RELEASE);
    char *text = file_text(path);
    if (toml_find(text, key_of(setting, key), line, sizeof line)) text = toml_change(text, key, written(setting, value, line));
    else text = setting_add(text, setting, value);
    say("setting %s = %s from the menu", settings[setting].name, value);
    if (!toml_write(path, text)) say("%s was not written", path);
    free(text);
}

const char *option_text(Setting setting) {
    const char *text = __atomic_load_n(&chosen[setting].value, __ATOMIC_ACQUIRE);
    if (!text || !*text) text = setting_usual(setting);
    return *text ? text : NULL;
}

uint64_t option(Setting setting) {
    const char *text = option_text(setting);
    return text ? strtoull(text, NULL, 0) : 0;
}

void settings_print(void) {
    for (Setting k = 0; k < SETTING_COUNT; ++k)
        if (chosen[k].value && *chosen[k].value && strcmp(chosen[k].value, setting_usual(k))) say("setting %s = %.200s from %s", settings[k].name, chosen[k].value, chosen[k].from_environment ? "the environment" : "the file");
}
