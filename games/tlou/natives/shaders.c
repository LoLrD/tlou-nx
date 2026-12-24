#include "../../../base/gpu/pm4/render.h"
#include "../../../base/gpu/shader/edit.h"

enum { COPY_WORDS = 0x82C46B8B };

const ShaderEdit shader_edits[] = {{0x42CB16A5, 69, 0x00060010, 0x00060F10}};
const u32 shader_edit_count = sizeof shader_edits / sizeof *shader_edits;

bool gpu_shader_copies(u64 hash) {
    static const u64 list[] = {COPY_WORDS};
    for (u32 k = 0; k < sizeof list / sizeof *list; ++k)
        if (list[k] == hash) return true;
    return false;
}
