#pragma once

#include "runtime.h"
#include "stance.h"

enum { MEASURED_LEVELS = 5 };
enum { NO_PICTURE = 1 << 30, WHOLE_STREET = 1 << 29 };

typedef struct {
    const char *name, *arguments, *input, *event;
    u32 settle_seconds, mark, rounds;
    const char *next;
    Stance stance;
    u32 before_seconds, steps_most;
} MeasurePlace;

typedef struct {
    Setting setting;
    const char *usual, *levels[MEASURED_LEVELS];
    void (*changed)(void);
    u32 places;
    const char *group;
    u32 warm_seconds;
} MeasuredSetting;

extern const MeasurePlace measure_places[];
extern const MeasuredSetting measured_settings[];
extern const u32 measure_place_count, measured_setting_count;

u32 measure_people(void);
u64 measure_game_time(void);

#if WITH_MEASURE
bool measuring(void);
bool measure_chosen(void);
bool measure_pictures(void);
const char *measure_own(Setting setting);
void measure_start(void);
bool measure_event(const char *name);
void measure_frame(void);
void measure_turn(void);
const char *measure_progress(void);
#else
static inline bool measuring(void) { return false; }
static inline bool measure_chosen(void) { return false; }
static inline bool measure_pictures(void) { return false; }
static inline const char *measure_own(Setting setting) { return NULL; }
static inline void measure_start(void) {}
static inline bool measure_event(const char *name) { return true; }
static inline void measure_frame(void) {}
static inline void measure_turn(void) {}
static inline const char *measure_progress(void) { return ""; }
#endif
