#pragma once

#include "runtime.h"

typedef enum { ANY_WORLD, WORLD_STANDS, WORLD_GOES } Stance;
typedef enum { STANCE_WAITS, STANCE_REACHED, STANCE_FAILED } StanceStep;

void stance_frame(void);
void stance_ask(void);
StanceStep stance_step(Stance wanted, u64 now);
bool stance_lost(Stance wanted);
