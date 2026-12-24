#include "../../../base/gpu/pm4/render.h"
#include "../../../base/gpu/shader/edit.h"

enum { COPY_WORDS = 0x82C46B8B, COPY_FEW_WORDS = 0x3F8BAC22, COUNT = 6 };

const ShaderEdit shader_edits[] = {{0x42CB16A5, 69, 0x00060010, 0x00060F10}};
const u32 shader_edit_count = sizeof shader_edits / sizeof *shader_edits;

u32 gpu_shader_copies(u64 hash, const u32 *user) { return hash == COPY_WORDS || hash == COPY_FEW_WORDS ? user[COUNT] : 0; }
