#pragma once

#include <stdbool.h>
#include <stddef.h>

char *toml_read(const char *path);
bool toml_write(const char *path, const char *text);
bool toml_find(const char *text, const char *key, char *out, size_t size);
char *toml_change(char *text, const char *key, const char *value);
char *toml_add(char *text, const char *section, const char *about, const char *key, const char *value);
