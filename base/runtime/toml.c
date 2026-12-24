#include "toml.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    size_t at, size;
} Part;

static const char BLANK[] = " \t";

static size_t line_end(const char *text, size_t at) { return at + strcspn(text + at, "\n"); }

static size_t next_line(const char *text, size_t at) {
    size_t end = line_end(text, at);
    return text[end] ? end + 1 : end;
}

static size_t word(const char *text, size_t at) { return at + strspn(text + at, BLANK); }

static bool value_part(const char *text, const char *key, Part *out) {
    size_t length = strlen(key);
    for (size_t line = 0; text[line]; line = next_line(text, line)) {
        size_t at = word(text, line);
        if (strncmp(text + at, key, length)) continue;
        at = word(text, at + length);
        if (text[at] != '=') continue;
        at = word(text, at + 1);
        size_t size = text[at] == '"' ? 1 + strcspn(text + at + 1, "\"\r\n") : strcspn(text + at, " \t\r\n#");
        *out = (Part){at, size + (text[at] == '"' && text[at + size] == '"')};
        return true;
    }
    return false;
}

static char *splice(char *text, Part part, const char *with) {
    size_t size = strlen(text), more = strlen(with);
    char *out = malloc(size - part.size + more + 1);
    memcpy(out, text, part.at);
    memcpy(out + part.at, with, more);
    strcpy(out + part.at + more, text + part.at + part.size);
    free(text);
    return out;
}

static bool section_end(const char *text, const char *section, size_t *out) {
    size_t length = strlen(section);
    bool inside = false;
    for (size_t line = 0; text[line]; line = next_line(text, line)) {
        size_t at = word(text, line);
        if (text[at] == '[') {
            if (inside) return true;
            inside = !strncmp(text + at + 1, section, length) && text[at + 1 + length] == ']';
        }
        if (inside && text[at + strspn(text + at, "\r")] != '\n') *out = next_line(text, line);
    }
    return inside;
}

char *toml_read(const char *path) {
    FILE *file = fopen(path, "rb");
    if (!file) return NULL;
    fseek(file, 0, SEEK_END);
    size_t size = (size_t)ftell(file);
    rewind(file);
    char *text = calloc(1, size + 1);
    size = fread(text, 1, size, file);
    text[size] = 0;
    fclose(file);
    return text;
}

bool toml_write(const char *path, const char *text) {
    char fresh[1024];
    snprintf(fresh, sizeof fresh, "%s.new", path);
    FILE *file = fopen(fresh, "wb");
    if (!file) return false;
    bool whole = fputs(text, file) >= 0;
    if (fclose(file) || !whole) return false;
    remove(path);
    return !rename(fresh, path);
}

bool toml_find(const char *text, const char *key, char *out, size_t size) {
    Part part;
    if (!value_part(text, key, &part)) return false;
    const char *from = text + part.at;
    bool quoted = *from == '"';
    if (quoted) part.size = strcspn(++from, "\"\r\n");
    snprintf(out, size, "%.*s", (int)part.size, from);
    if (!quoted && !strcmp(out, "true")) snprintf(out, size, "1");
    if (!quoted && !strcmp(out, "false")) snprintf(out, size, "0");
    return true;
}

char *toml_change(char *text, const char *key, const char *value) {
    Part part;
    return value_part(text, key, &part) ? splice(text, part, value) : text;
}

char *toml_add(char *text, const char *section, const char *about, const char *key, const char *value) {
    char entry[2048], head[64] = "";
    Part part = {0, 0};
    if (!section_end(text, section, &part.at)) {
        part.at = strlen(text);
        snprintf(head, sizeof head, "%s[%s]\n", part.at ? "\n" : "", section);
    }
    bool open = part.at && text[part.at - 1] != '\n';
    snprintf(entry, sizeof entry, "%s%s\n# %s\n%s = %s\n", open ? "\n" : "", head, about, key, value);
    return splice(text, part, entry);
}
