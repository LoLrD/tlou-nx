#include "../../../base/gpu/pm4/render.h"
#include "../../../base/gpu/shader/edit.h"

enum { COPY_WORDS = 0x82C46B8B, COPY_FEW_WORDS = 0x3F8BAC22, COUNT = 6, FILL = 0x3F8640E, FILL_BYTES = 8, VALUE = 4 };

const ShaderEdit shader_edits[] = {{0x42CB16A5, 69, 0x00060010, 0x00060F10}};
const u32 shader_edit_count = sizeof shader_edits / sizeof *shader_edits;

const SkinShader *gpu_shader_skin(u64 hash) {
    static const SkinShader list[] = {{0x75B23A3E, 0, 1, 3, 4}, {0x68306621, 0, 1, 4, 5}};
    for (u32 k = 0; k < sizeof list / sizeof *list; ++k)
        if (list[k].hash == hash) return &list[k];
    return NULL;
}

const FarShader *gpu_shader_far(u64 hash) {
    static const FarShader quad = {0x25E38E31, 0, 5, 2};
    return hash == quad.hash ? &quad : NULL;
}

u32 gpu_shader_copies(u64 hash, const u32 *user) { return hash == COPY_WORDS || hash == COPY_FEW_WORDS ? user[COUNT] : 0; }

u32 gpu_shader_fills(u64 hash, const u32 *user, u32 *value) {
    *value = user[VALUE];
    return hash == FILL && user[VALUE] == user[VALUE + 1] ? FILL_BYTES : 0;
}
