#pragma once

#include "runtime.h"

enum { MEASURED_LEVELS = 5 };
enum { NO_PICTURE = 1 << 30 };

typedef struct {
    const char *name, *arguments, *input, *event;
    u32 settle_seconds, mark;
} MeasurePlace;

typedef struct {
    Setting setting;
    const char *usual, *levels[MEASURED_LEVELS];
    void (*changed)(void);
    u32 places;
} MeasuredSetting;

extern const MeasurePlace measure_places[];
extern const MeasuredSetting measured_settings[];
extern const u32 measure_place_count, measured_setting_count;

bool measuring(void);
bool measure_chosen(void);
const char *measure_own(Setting setting);
void measure_start(void);
bool measure_event(const char *name);
void measure_frame(void);
void measure_turn(void);
const char *measure_progress(void);
