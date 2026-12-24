#pragma once

#include <stdbool.h>

bool folder_exists(const char *path);
bool folder_copy(const char *from, const char *to);
bool folder_flush(const char *path);
void folder_remove(const char *path);
