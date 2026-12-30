#pragma once

#include <string.h>

#include "../pm4/numbers.h"
#include "../pm4/ways.h"
#include "gcn_recompiler.h"
#include "video_core/amdgpu/resource.h"

struct BufferRange {
    u64 at;
    u32 size;
};

static inline bool is_direct(const gcn_sharp_fetch &sharp, u32 change) { return ways.looks && !sharp.kind && change == GCN_POSTOP_NONE; }

template <typename Stage>
bool buffer_words(const Stage &stage, size_t number, u32 *words) {
    const gcn_buffer_binding &binding = stage.shader->buffers[number];
    if (binding.type != GCN_BUFFER_GUEST || !is_direct(binding.sharp, binding.post_op)) return gcn_shader_fetch_buffer_sharp(stage.shader->shader, (u32)number, stage.flat.data(), stage.code, words);
    AmdGpu::Buffer buffer;
    memcpy(&buffer, stage.flat.data() + binding.sharp.offsets[0], sizeof buffer);
    if (!buffer.Valid()) buffer = AmdGpu::Buffer::Null();
    memcpy(words, &buffer, sizeof buffer);
    return buffer.base_address;
}

template <typename Stage>
bool buffer_range(const Stage &stage, size_t number, BufferRange *range) {
    AmdGpu::Buffer buffer;
    if (!buffer_words(stage, number, (u32 *)&buffer)) return false;
    *range = {buffer.base_address, buffer.GetSize()};
    return true;
}

template <typename Stage>
bool image_words(const Stage &stage, size_t number, u32 *words) {
    const gcn_image_binding &binding = stage.shader->images[number];
    if (binding.is_r128 || binding.table != UINT32_MAX || !is_direct(binding.sharp, binding.post_op)) return gcn_shader_fetch_image_sharp(stage.shader->shader, (u32)number, stage.flat.data(), words);
    AmdGpu::Image image;
    memcpy(&image, stage.flat.data() + binding.sharp.offsets[0], sizeof image);
    AmdGpu::DataFormat format = image.GetDataFmt();
    bool fits = image.Valid() && (!binding.is_depth || format == AmdGpu::DataFormat::Format16 || format == AmdGpu::DataFormat::Format32);
    if (!fits) image = AmdGpu::Image::Null(binding.is_depth);
    memcpy(words, &image, sizeof image);
    return fits && image.Address() && format != AmdGpu::DataFormat::FormatInvalid;
}

template <typename Stage>
bool sampler_words(const Stage &stage, size_t number, u32 *words) {
    const gcn_sampler_binding &binding = stage.shader->samplers[number];
    if (!is_direct(binding.sharp, binding.post_op)) return gcn_shader_fetch_sampler_sharp(stage.shader->shader, (u32)number, stage.flat.data(), words);
    AmdGpu::Sampler sampler;
    memcpy(&sampler, stage.flat.data() + binding.sharp.offsets[0], sizeof sampler);
    memcpy(words, &sampler, sizeof sampler);
    return sampler.Valid();
}
