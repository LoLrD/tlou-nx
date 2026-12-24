#include "../../../base/gpu/pm4/render.h"

enum { COPY_WORDS = 0x82C46B8B };

bool gpu_shader_copies(u64 hash) {
    static const u64 list[] = {COPY_WORDS};
    for (u32 k = 0; k < sizeof list / sizeof *list; ++k)
        if (list[k] == hash) return true;
    return false;
}
