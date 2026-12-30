#pragma once

#include "settings.h"

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

extern bool keys_watched;
void watch_worked(Setting key);

static inline void key_worked(Setting key) {
    if (__atomic_load_n(&keys_watched, __ATOMIC_RELAXED)) watch_worked(key);
}

static inline bool key_did(Setting key, bool did) {
    if (did) key_worked(key);
    return did;
}

#ifdef __cplusplus
}
#endif
