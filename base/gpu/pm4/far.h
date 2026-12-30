#pragma once

#include "late.h"
#include "video_core/amdgpu/regs.h"

template <typename Stage>
const float *far_buffer(const Stage &stage, u32 number, u32 *count) {
    constexpr u32 MOST = 4096;
    BufferRange about;
    if (number >= stage.shader->buffers.size() || !buffer_range(stage, number, &about)) return nullptr;
    if (about.size > MOST || !guest_present(about.at, about.size)) return nullptr;
    *count = about.size / 4;
    return (const float *)guest_latest(about.at, about.size);
}

template <typename Stage>
bool far_points(const Stage &stage, const FarShader &shader) {
    u32 points = 0, rows = 0;
    const float *point = far_buffer(stage, shader.points, &points), *row = far_buffer(stage, shader.matrix, &rows);
    if (!point || !row || rows < 16 || points < shader.step) return false;
    for (; points >= shader.step; points -= shader.step, point += shader.step) {
        float depth = row[8] * point[0] + row[9] * point[1] + row[10] * point[2] + row[11];
        float whole = row[12] * point[0] + row[13] * point[1] + row[14] * point[2] + row[15];
        if (depth != whole || !(whole > 0)) return false;
    }
    return true;
}

template <typename Stage>
bool far_draw(const AmdGpu::Regs &registers, const Stage &stage) {
    const FarShader *shader = ways.far ? gpu_shader_far(stage.shader->info.pgm_hash) : nullptr;
    const AmdGpu::DepthControl &control = registers.depth_control;
    if (!shader || control.stencil_enable || !control.depth_enable || control.depth_func != AmdGpu::CompareFunc::LessEqual || registers.polygon_control.NeedsBias()) return false;
    float scale = registers.viewport_control.zscale_enable ? registers.viewports[0].zscale : 1, offset = registers.viewport_control.zoffset_enable ? registers.viewports[0].zoffset : 0;
    return key_did(SET_SKIP_FAR, offset + scale == 1 && far_points(stage, *shader));
}
