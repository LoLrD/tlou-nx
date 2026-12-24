#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { SWITCH_CHUNK = 2 << 20 };

typedef struct {
    uint64_t base, size;
} SwitchSpace;

void switch_memory_start(void);
SwitchSpace switch_game_space(void);
bool switch_memory_commit(uint64_t at);
bool switch_memory_committed(uint64_t at);
uint32_t switch_memory_changes(void);
const char *switch_shader_file(void);
void switch_monitor_frame(uint32_t width, uint32_t height);
void switch_memory_describe(char *out, size_t size);

#ifdef __cplusplus
}
#endif
