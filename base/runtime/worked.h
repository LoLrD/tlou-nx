#pragma once

#include "settings.h"

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#if WITH_MEASURE
extern bool keys_watched;
void watch_worked(Setting key);

static inline void key_worked(Setting key) {
    if (__atomic_load_n(&keys_watched, __ATOMIC_RELAXED)) watch_worked(key);
}
#else
static inline void key_worked(Setting key) {}
#endif

static inline bool key_did(Setting key, bool did) {
    if (did) key_worked(key);
    return did;
}

#ifdef __cplusplus
}
#endif
