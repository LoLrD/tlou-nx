#pragma once

#include "runtime.h"

#include <stdio.h>

void keys_read(u32 which, const char *place, const char *launch);
void keys_choose(u32 which);
u32 keys_steps(void);
void keys_apply(u32 step);
void keys_back(void);
bool keys_named(const char *names);
void picture_line(char *out, size_t size);
void keys_names_write(FILE *file);
void keys_step_write(FILE *file, u32 step);
