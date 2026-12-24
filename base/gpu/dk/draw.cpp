#include "dk.h"

#include <algorithm>
#include <math.h>
#include <string.h>

namespace {

using AmdGpu::PrimitiveType;

struct Target {
    Image *image;
    DkImageView view;
    DkImageFormat format;
    bool clear, whole;
    float color[4];
};

struct Pass {
    Target colors[8], depth;
    bool stencil, depth_write;
    float clear_depth;
    u32 clear_stencil, width, height;
};

struct Bound {
    u32 images[128][16];
    std::vector<Image *> written, sampled;
};

struct Attached {
    Image *image;
    u32 level, layer;
    DkImageFormat format;
    bool operator==(const Attached &other) const { return !memcmp(this, &other, sizeof *this); }
};

enum { SKIP_SHADER, SKIP_TARGET, SKIP_STAGES, SKIP_KIND, SKIP_EMPTY, SKIP_MODE, SKIPS };

Attached attached[9], wished[9];
u64 attached_batch, attached_since, skipped[SKIPS], drawn, dispatched;
Span global_store;
Marks global_marks;
bool state_known;

template <typename Item, typename Work>
void put_list(const Item *items, u32 count, Work work) {
    auto send = [&]<u32 MOST>() {
        struct List {
            Item items[MOST];
        } list;
        memcpy(list.items, items, count * sizeof(Item));
        put([=](DkCmdBuf to) { work(to, list.items, count); });
    };
    if (count <= 4) send.template operator()<4>();
    else if (count <= 12) send.template operator()<12>();
    else send.template operator()<32>();
}

float half(u32 value) {
    __fp16 number;
    u16 raw = (u16)value;
    memcpy(&number, &raw, 2);
    return number;
}

float small(u32 value, u32 bits) {
    u32 exponent = value >> bits & 31, fraction = value & ((1u << bits) - 1);
    return exponent ? ldexpf(1.0f + (float)fraction / (float)(1u << bits), (int)exponent - 15) : ldexpf((float)fraction / (float)(1u << bits), -14);
}

void clear_color(const AmdGpu::ColorBuffer &target, float *out) {
    u32 a = target.clear_word0, b = target.clear_word1;
    bool real = target.GetNumberFmt() == AmdGpu::NumberFormat::Float;
    auto set = [&](float x, float y, float z, float w) { out[0] = x, out[1] = y, out[2] = z, out[3] = w; };
    switch (target.GetDataFmt()) {
    case AmdGpu::DataFormat::Format8_8_8_8: return set((a & 255) / 255.0f, (a >> 8 & 255) / 255.0f, (a >> 16 & 255) / 255.0f, (a >> 24) / 255.0f);
    case AmdGpu::DataFormat::Format2_10_10_10: return set((a & 1023) / 1023.0f, (a >> 10 & 1023) / 1023.0f, (a >> 20 & 1023) / 1023.0f, (a >> 30) / 3.0f);
    case AmdGpu::DataFormat::Format10_11_11: return set(small(a & 0x7FF, 6), small(a >> 11 & 0x7FF, 6), small(a >> 22, 5), 1);
    case AmdGpu::DataFormat::Format16_16_16_16:
        return real ? set(half(a), half(a >> 16), half(b), half(b >> 16)) : set((a & 0xFFFF) / 65535.0f, (a >> 16) / 65535.0f, (b & 0xFFFF) / 65535.0f, (b >> 16) / 65535.0f);
    case AmdGpu::DataFormat::Format16_16: return real ? set(half(a), half(a >> 16), 0, 1) : set((a & 0xFFFF) / 65535.0f, (a >> 16) / 65535.0f, 0, 1);
    case AmdGpu::DataFormat::Format16: return set(real ? half(a) : (a & 0xFFFF) / 65535.0f, 0, 0, 1);
    case AmdGpu::DataFormat::Format8: return set((a & 255) / 255.0f, 0, 0, 1);
    case AmdGpu::DataFormat::Format8_8: return set((a & 255) / 255.0f, (a >> 8 & 255) / 255.0f, 0, 1);
    case AmdGpu::DataFormat::Format32: {
        float value;
        memcpy(&value, &a, 4);
        return set(value, 0, 0, 1);
    }
    default: return set(0, 0, 0, 0);
    }
}

DkBlendFactor factor(AmdGpu::BlendControl::BlendFactor value) {
    using F = AmdGpu::BlendControl::BlendFactor;
    switch (value) {
    case F::Zero: return DkBlendFactor_Zero;
    case F::SrcColor: return DkBlendFactor_SrcColor;
    case F::OneMinusSrcColor: return DkBlendFactor_InvSrcColor;
    case F::SrcAlpha: return DkBlendFactor_SrcAlpha;
    case F::OneMinusSrcAlpha: return DkBlendFactor_InvSrcAlpha;
    case F::DstAlpha: return DkBlendFactor_DstAlpha;
    case F::OneMinusDstAlpha: return DkBlendFactor_InvDstAlpha;
    case F::DstColor: return DkBlendFactor_DstColor;
    case F::OneMinusDstColor: return DkBlendFactor_InvDstColor;
    case F::SrcAlphaSaturate: return DkBlendFactor_SrcAlphaSaturate;
    case F::ConstantColor: return DkBlendFactor_ConstColor;
    case F::OneMinusConstantColor: return DkBlendFactor_InvConstColor;
    case F::Src1Color: return DkBlendFactor_Src1Color;
    case F::InvSrc1Color: return DkBlendFactor_InvSrc1Color;
    case F::Src1Alpha: return DkBlendFactor_Src1Alpha;
    case F::InvSrc1Alpha: return DkBlendFactor_InvSrc1Alpha;
    case F::ConstantAlpha: return DkBlendFactor_ConstAlpha;
    case F::OneMinusConstantAlpha: return DkBlendFactor_InvConstAlpha;
    default: return DkBlendFactor_One;
    }
}

DkBlendOp operation(AmdGpu::BlendControl::BlendFunc value) {
    static const DkBlendOp all[8] = {DkBlendOp_Add, DkBlendOp_Sub, DkBlendOp_Min, DkBlendOp_Max, DkBlendOp_RevSub, DkBlendOp_Add, DkBlendOp_Add, DkBlendOp_Add};
    return all[(u32)value];
}

DkStencilOp stencil(AmdGpu::StencilFunc value) {
    using S = AmdGpu::StencilFunc;
    switch (value) {
    case S::Zero: return DkStencilOp_Zero;
    case S::Ones: case S::ReplaceTest: case S::ReplaceOp: return DkStencilOp_Replace;
    case S::AddClamp: return DkStencilOp_Incr;
    case S::SubClamp: return DkStencilOp_Decr;
    case S::Invert: return DkStencilOp_Invert;
    case S::AddWrap: return DkStencilOp_IncrWrap;
    case S::SubWrap: return DkStencilOp_DecrWrap;
    default: return DkStencilOp_Keep;
    }
}

void textures_prepare(Stage &stage, Bound &bound) {
    for (size_t k = 0; k < stage.shader->images.size() && k < 128; ++k) {
        const gcn_image_binding &binding = stage.shader->images[k];
        u32 words[8];
        Place place = gcn_shader_fetch_image_sharp(stage.shader->shader, (u32)k, stage.flat.data(), words) ? image_of(words, binding.is_storage) : Place{};
        for (u32 level = 0; level < binding.num_bindings && level < 16; ++level) bound.images[k][level] = place.image ? image_view(place, words, binding, level) : image_null(binding.view_type, binding.is_storage);
        if (place.image) (binding.is_storage ? bound.written : bound.sampled).push_back(place.image);
    }
}

struct PushData {
    float xoffset, yoffset, xscale, yscale;
    u32 offsets[12];
    u32 sizes[GCN_MAX_BUFFERS];
    float point_size;
    u32 object_id, pad[2];
};

u64 constants_copied;

void constants_fill(Span block, u32 at, u64 from, u64 room, u32 bytes) {
    u32 inside = (u32)std::min<u64>(room, bytes);
    if (inside < bytes) memset(block.cpu + at + inside, 0, bytes - inside);
    if (!inside) return;
    if (!guest_pending(from, inside)) {
        memcpy(block.cpu + at, (const void *)from, inside);
        return;
    }
    DkGpuAddr source = guest_gpu(from, inside, false);
    barrier_wanted();
    barrier_place();
    put([=](DkCmdBuf to) { dkCmdBufCopyBuffer(to, source, block.gpu + at, inside); });
    barrier_wanted();
    ++constants_copied;
}

void stage_bind(const GpuState *state, Stage &stage, const Bound &bound, DkStage where) {
    Built *shader = stage.shader;
    const PackEntry *pack = shader->pack;
    const AmdGpu::Regs &registers = registers_of(state);
    const AmdGpu::ViewportBounds &port = registers.viewports[0];
    PushData push = {};
    push.xoffset = registers.viewport_control.xoffset_enable ? port.xoffset : 0;
    push.xscale = registers.viewport_control.xscale_enable ? port.xscale : 1;
    push.yoffset = registers.viewport_control.yoffset_enable ? port.yoffset : 0;
    push.yscale = registers.viewport_control.yscale_enable ? port.yscale : 1;
    push.point_size = 1;
    DkBufExtents extents[PACK_BUFFERS] = {};
    Span constants = {};
    u32 filled = pack->flat * 4;
    if (pack->words) {
        u8 *data;
        constants = upload_room(pack->words * 4, &data);
        u32 size = std::min<u32>((u32)stage.flat.size() * 4, filled);
        memcpy(data, stage.flat.data(), size);
        memset(data + size, 0, filled - size);
    }
    for (u32 slot = 0; slot < pack->buffer_count; ++slot) {
        const gcn_buffer_binding &binding = shader->buffers[pack->buffers[slot]];
        extents[slot] = {global_store.gpu, 256};
        u32 first = pack->constants[slot][0] * 4u, bytes = pack->constants[slot][1] * 4u, at = filled;
        filled += bytes;
        switch (binding.type) {
        case GCN_BUFFER_GUEST: {
            u32 words[4];
            gcn_buffer_desc about;
            u64 start, end;
            bool found = gcn_shader_fetch_buffer_sharp(shader->shader, pack->buffers[slot], stage.flat.data(), stage.code, words);
            if (found) gcn_decode_buffer(words, &about);
            found = found && about.size_bytes && guest_mapping(about.base_address, &start, &end);
            u32 size = found ? (u32)std::min<u64>(about.size_bytes, end - about.base_address) : 0;
            if (bytes) {
                constants_fill(constants, at, found ? (about.base_address & ~3ull) + first : 0, size > first ? size - first : 0, bytes);
                break;
            }
            if (!found) break;
            DkGpuAddr gpu = guest_gpu(about.base_address, size, binding.is_written);
            if (gpu == DK_GPU_ADDR_INVALID) break;
            extents[slot] = {gpu & ~3ull, (u32)(size + (gpu & 3))};
            if (binding.buffer_slot < GCN_MAX_BUFFERS) push.sizes[binding.buffer_slot] = (u32)(size + (gpu & 3));
            if (binding.is_written) guest_written(about.base_address, size), hazards.range(about.base_address, size, true);
            if (binding.is_read || !binding.is_written) hazards.range(about.base_address, size, false);
            break;
        }
        case GCN_BUFFER_GDS: extents[slot] = {global_store.gpu, 65536}, hazards.image(global_marks, Use::Store); break;
        case GCN_BUFFER_BDA_PAGETABLE: guest_window_ready(), hazards.everything(where == DkStage_Compute), extents[slot] = {guest_window(0), ~0u}; break;
        case GCN_BUFFER_FAULT_BUFFER: extents[slot] = {guest_window(1), ~0u}; break;
        case GCN_BUFFER_CLIP_PLANES: extents[slot] = {upload(&registers.clip_user_data[0], 96).gpu, 96}; break;
        default: break;
        }
    }
    u32 bound_count = std::min<u32>(pack->buffer_count, PACK_BOUND);
    if (pack->buffer_count > PACK_BOUND) {
        u64 rest[PACK_BUFFERS - PACK_BOUND][2] = {};
        for (u32 slot = PACK_BOUND; slot < pack->buffer_count; ++slot) rest[slot - PACK_BOUND][0] = extents[slot].addr, rest[slot - PACK_BOUND][1] = extents[slot].size;
        DkGpuAddr gpu = upload(rest, sizeof rest).gpu;
        put([=](DkCmdBuf to) { dkCmdBufBindUniformBuffer(to, where, PACK_REST, gpu, sizeof(u64[PACK_BUFFERS - PACK_BOUND][2])); });
    }
    if (bound_count) put_list(extents, bound_count, [=](DkCmdBuf to, const DkBufExtents *list, u32 count) { dkCmdBufBindStorageBuffers(to, where, 0, list, count); });
    if (pack->words) {
        DkGpuAddr gpu = constants.gpu;
        u32 size = (pack->words * 4 + 255) & ~255u;
        put([=](DkCmdBuf to) { dkCmdBufBindUniformBuffer(to, where, PACK_FLAT, gpu, size); });
    }
    if (pack->push) {
        DkGpuAddr gpu = upload(&push, sizeof push).gpu;
        put([=](DkCmdBuf to) { dkCmdBufBindUniformBuffer(to, where, 0, gpu, (sizeof(PushData) + 255) & ~255u); });
    }
    DkResHandle handles[PACK_TEXTURES], storage[PACK_STORAGE];
    for (u32 slot = 0; slot < pack->texture_count; ++slot) {
        u32 image = pack->textures[slot][0], number = pack->textures[slot][1], sampler = 0;
        if (number != UINT16_MAX) {
            u32 words[4] = {};
            gcn_shader_fetch_sampler_sharp(shader->shader, number, stage.flat.data(), words);
            sampler = sampler_of(words, shader->samplers[number].is_depth);
        }
        handles[slot] = dkMakeTextureHandle(bound.images[image][0], sampler);
    }
    if (pack->texture_count) put_list(handles, pack->texture_count, [=](DkCmdBuf to, const DkResHandle *list, u32 count) { dkCmdBufBindTextures(to, where, 0, list, count); });
    for (u32 slot = 0; slot < pack->storage_count; ++slot) storage[slot] = dkMakeImageHandle(bound.images[pack->storage[slot] & 255][pack->storage[slot] >> 8]);
    if (pack->storage_count) put_list(storage, pack->storage_count, [=](DkCmdBuf to, const DkResHandle *list, u32 count) { dkCmdBufBindImages(to, where, 0, list, count); });
    for (Image *image : bound.sampled) hazards.image(image->marks, Use::Sample);
    for (Image *image : bound.written) hazards.image(image->marks, Use::Store);
}

bool targets_find(const GpuState *state, Pass &pass) {
    const AmdGpu::Regs &registers = registers_of(state);
    pass = {};
    memset(wished, 0, sizeof wished);
    u32 width = std::min<u32>(registers.screen_scissor.GetWidth(), registers.generic_scissor.GetWidth()), height = std::min<u32>(registers.screen_scissor.GetHeight(), registers.generic_scissor.GetHeight());
    width = width ? width : 16384;
    height = height ? height : 16384;
    pass.width = pass.height = 16384;
    bool any = false;
    for (u32 k = 0; k < 8; ++k) {
        const AmdGpu::ColorBuffer &target = registers.color_buffers[k];
        if (!target || !(registers.color_target_mask.GetMask(k) & registers.color_shader_mask.GetMask(k)) || registers.color_control.mode == AmdGpu::ColorControl::OperationMode::Disable) continue;
        Place place = image_color(target, width, height);
        Image *image = place.image;
        if (!image) continue;
        Target &out = pass.colors[k];
        out.image = image;
        out.format = color_format(target.GetDataFmt(), target.GetNumberFmt());
        out.view = target_view(place, out.format, target.BaseSlice());
        wished[k].image = image;
        wished[k].level = place.level;
        wished[k].layer = target.BaseSlice();
        wished[k].format = out.format;
        AmdGpu::NumberFormat number = target.GetNumberFmt();
        out.whole = number == AmdGpu::NumberFormat::Uint || number == AmdGpu::NumberFormat::Sint;
        if (target.info.fast_clear && target.CmaskAddress()) {
            meta_register(target.CmaskAddress());
            out.clear = meta_take(target.CmaskAddress());
            clear_color(target, out.color);
        }
        pass.width = std::min(pass.width, std::max(image->surface.width >> place.level, 1u));
        pass.height = std::min(pass.height, std::max(image->surface.height >> place.level, 1u));
        any = true;
    }
    if (registers.depth_buffer.DepthValid() && (registers.depth_control.depth_enable || registers.depth_control.stencil_enable || registers.depth_render_control.depth_clear_enable)) {
        Image *image = image_depth(registers, any ? pass.width : width, any ? pass.height : height);
        if (image) {
            pass.depth.image = image;
            pass.depth.format = image->format;
            pass.depth.view = target_view({image, 0}, image->format, registers.depth_view.slice_start);
            wished[8].image = image;
            wished[8].layer = registers.depth_view.slice_start;
            wished[8].format = image->format;
            pass.stencil = image->format == DkImageFormat_ZF32_X24S8;
            pass.depth_write = registers.depth_control.depth_write_enable && !registers.depth_view.z_read_only;
            pass.clear_depth = registers.depth_clear;
            pass.clear_stencil = registers.stencil_clear & 255;
            if (registers.depth_buffer.z_info.tile_surface_enable && registers.depth_htile_data_base.address) {
                meta_register(registers.depth_htile_data_base.GetAddress());
                pass.depth.clear = meta_take(registers.depth_htile_data_base.GetAddress());
            }
            pass.depth.clear |= registers.depth_render_control.depth_clear_enable && registers.depth_control.depth_enable && pass.depth_write;
            pass.width = std::min(pass.width, image->surface.width);
            pass.height = std::min(pass.height, image->surface.height);
            any = true;
        }
    }
    return any;
}

bool pass_continues(const Pass &pass, const Bound *bounds) {
    if (attached_batch != batch_number || memcmp(attached, wished, sizeof attached)) return false;
    if (pass.depth.clear) return false;
    for (const Target &color : pass.colors)
        if (color.clear) return false;
    for (u32 stage = 0; stage < 2; ++stage)
        for (Image *image : bounds[stage].sampled) {
            for (const Target &color : pass.colors)
                if (color.image == image) return false;
            if (pass.depth.image == image && image->order > attached_since) return false;
        }
    return true;
}

void pass_begin(const Pass &pass) {
    for (const Target &color : pass.colors)
        if (color.image) hazards.image(color.image->marks, Use::Draw);
    if (pass.depth.image) hazards.image(pass.depth.image->marks, Use::Draw);
    hazards_place(false);
    struct Targets {
        DkImageView views[9];
        float colors[8][4];
        bool present[8], clears[8], whole[8], depth, clear_depth, stencil;
        float far;
        u8 mark;
        u32 count, width, height;
    } about = {};
    for (u32 k = 0; k < 8; ++k) {
        const Target &color = pass.colors[k];
        about.present[k] = color.image;
        if (!color.image) continue;
        about.views[k] = color.view;
        about.clears[k] = color.clear;
        about.whole[k] = color.whole;
        memcpy(about.colors[k], color.color, sizeof color.color);
        about.count = k + 1;
    }
    about.depth = pass.depth.image;
    if (about.depth) about.views[8] = pass.depth.view;
    about.clear_depth = pass.depth.clear;
    about.stencil = pass.stencil;
    about.far = pass.clear_depth;
    about.mark = (u8)pass.clear_stencil;
    about.width = pass.width;
    about.height = pass.height;
    put([=](DkCmdBuf to) {
        const DkImageView *colors[8];
        bool any = about.clear_depth;
        for (u32 k = 0; k < about.count; ++k) colors[k] = &about.views[about.present[k] ? k : about.count - 1], any |= about.clears[k];
        dkCmdBufBindRenderTargets(to, colors, about.count, about.depth ? &about.views[8] : NULL);
        if (!any) return;
        DkViewport whole = {0, 0, (float)about.width, (float)about.height, 0, 1};
        DkScissor all = {0, 0, about.width, about.height};
        dkCmdBufSetViewports(to, 0, &whole, 1);
        dkCmdBufSetScissors(to, 0, &all, 1);
        DkColorWriteState writes;
        dkColorWriteStateDefaults(&writes);
        dkCmdBufBindColorWriteState(to, &writes);
        for (u32 k = 0; k < about.count; ++k) {
            const float *color = about.colors[k];
            if (!about.clears[k]) continue;
            if (about.whole[k]) dkCmdBufClearColorUint(to, k, DkColorMask_RGBA, (u32)color[0], (u32)color[1], (u32)color[2], (u32)color[3]);
            else dkCmdBufClearColor(to, k, DkColorMask_RGBA, color);
        }
        if (about.clear_depth) dkCmdBufClearDepthStencil(to, true, about.far, about.stencil ? 255 : 0, about.mark);
    });
    state_known = false;
    memcpy(attached, wished, sizeof attached);
    attached_batch = batch_number;
    attached_since = work_order;
}

struct State {
    DkViewport view;
    DkScissor scissor;
    u32 upside_down;
    DkRasterizerState raster;
    float bias[3];
    u32 restart, restart_index;
    DkColorState color;
    DkColorWriteState writes;
    DkBlendState blends[8];
    float constants[4];
    DkDepthStencilState depth;
    u8 marks[2][3];
};

u64 states_kept;

void state_send(DkCmdBuf to, const State &state, u32 changed) {
    if (changed & 1) {
        DkViewportSwizzle axes = {DkSwizzle_PositiveX, state.upside_down ? DkSwizzle_NegativeY : DkSwizzle_PositiveY, DkSwizzle_PositiveZ, DkSwizzle_PositiveW};
        dkCmdBufSetViewports(to, 0, &state.view, 1);
        dkCmdBufSetViewportSwizzles(to, 0, &axes, 1);
        dkCmdBufSetScissors(to, 0, &state.scissor, 1);
    }
    if (changed & 2) {
        dkCmdBufBindRasterizerState(to, &state.raster);
        dkCmdBufSetDepthBias(to, state.bias[0], state.bias[1], state.bias[2]);
        dkCmdBufSetPrimitiveRestart(to, state.restart, state.restart_index);
    }
    if (changed & 4) {
        dkCmdBufBindColorState(to, &state.color);
        dkCmdBufBindColorWriteState(to, &state.writes);
        dkCmdBufBindBlendStates(to, 0, state.blends, 8);
        dkCmdBufSetBlendConst(to, state.constants[0], state.constants[1], state.constants[2], state.constants[3]);
    }
    if (changed & 8) {
        dkCmdBufSetStencil(to, DkFace_Front, state.marks[0][0], state.marks[0][1], state.marks[0][2]);
        dkCmdBufSetStencil(to, DkFace_Back, state.marks[1][0], state.marks[1][1], state.marks[1][2]);
        dkCmdBufBindDepthStencilState(to, &state.depth);
    }
}

DkPrimitive primitive(PrimitiveType type) {
    switch (type) {
    case PrimitiveType::PointList: return DkPrimitive_Points;
    case PrimitiveType::LineList: return DkPrimitive_Lines;
    case PrimitiveType::LineStrip: return DkPrimitive_LineStrip;
    case PrimitiveType::LineLoop: return DkPrimitive_LineLoop;
    case PrimitiveType::TriangleStrip: return DkPrimitive_TriangleStrip;
    case PrimitiveType::TriangleFan: return DkPrimitive_TriangleFan;
    case PrimitiveType::QuadList: return DkPrimitive_Quads;
    case PrimitiveType::QuadStrip: return DkPrimitive_QuadStrip;
    case PrimitiveType::Polygon: return DkPrimitive_Polygon;
    default: return DkPrimitive_Triangles;
    }
}

void blend_set(State &state, const AmdGpu::Regs &registers, const Pass &pass) {
    DkColorState &color = state.color;
    DkColorWriteState &writes = state.writes;
    DkBlendState *blends = state.blends;
    dkColorStateDefaults(&color);
    writes.masks = 0;
    for (u32 k = 0; k < 8; ++k) {
        dkBlendStateDefaults(&blends[k]);
        if (!pass.colors[k].image) continue;
        const AmdGpu::ColorBuffer &target = registers.color_buffers[k];
        AmdGpu::CompMapping order = target.Swizzle();
        u32 given = registers.color_target_mask.GetMask(k) & registers.color_shader_mask.GetMask(k), mask = 0;
        AmdGpu::CompSwizzle from[4] = {order.r, order.g, order.b, order.a};
        for (u32 n = 0; n < 4; ++n)
            if ((u32)from[n] >= 4 && given >> ((u32)from[n] - 4) & 1) mask |= 1u << n;
        dkColorWriteStateSetMask(&writes, k, given == 15 ? 15 : mask);
        const AmdGpu::BlendControl &blend = registers.blend_control[k];
        if (!blend.enable || pass.colors[k].whole || target.info.blend_bypass) continue;
        dkColorStateSetBlendEnable(&color, k, true);
        dkBlendStateSetOps(&blends[k], operation(blend.color_func), operation(blend.separate_alpha_blend ? blend.alpha_func : blend.color_func));
        dkBlendStateSetFactors(&blends[k], factor(blend.color_src_factor), factor(blend.color_dst_factor), factor(blend.separate_alpha_blend ? blend.alpha_src_factor : blend.color_src_factor),
                               factor(blend.separate_alpha_blend ? blend.alpha_dst_factor : blend.color_dst_factor));
    }
    memcpy(state.constants, &registers.blend_constants[0], sizeof state.constants);
}

void depth_set(State &all, const AmdGpu::Regs &registers, const Pass &pass) {
    const AmdGpu::DepthControl &control = registers.depth_control;
    DkDepthStencilState &state = all.depth;
    dkDepthStencilStateDefaults(&state);
    state.depthTestEnable = pass.depth.image && control.depth_enable;
    state.depthWriteEnable = state.depthTestEnable && pass.depth_write;
    state.depthCompareOp = (DkCompareOp)((u32)control.depth_func + 1);
    state.stencilTestEnable = pass.depth.image && pass.stencil && control.stencil_enable;
    if (state.stencilTestEnable) {
        const auto &ops = registers.stencil_control;
        state.stencilFrontFailOp = stencil(ops.stencil_fail_front);
        state.stencilFrontPassOp = stencil(ops.stencil_zpass_front);
        state.stencilFrontDepthFailOp = stencil(ops.stencil_zfail_front);
        state.stencilFrontCompareOp = (DkCompareOp)((u32)control.stencil_ref_func + 1);
        bool two = control.backface_enable;
        state.stencilBackFailOp = two ? stencil(ops.stencil_fail_back) : state.stencilFrontFailOp;
        state.stencilBackPassOp = two ? stencil(ops.stencil_zpass_back) : state.stencilFrontPassOp;
        state.stencilBackDepthFailOp = two ? stencil(ops.stencil_zfail_back) : state.stencilFrontDepthFailOp;
        state.stencilBackCompareOp = two ? (DkCompareOp)((u32)control.stencil_bf_func + 1) : state.stencilFrontCompareOp;
        auto reference = [](const AmdGpu::StencilRefMask &mask, AmdGpu::StencilFunc function) -> u8 { return (u8)(function == AmdGpu::StencilFunc::ReplaceOp ? mask.stencil_op_val : function == AmdGpu::StencilFunc::Ones ? 255 : mask.stencil_test_val); };
        const auto &front = registers.stencil_ref_front, &back = two ? registers.stencil_ref_back : registers.stencil_ref_front;
        u8 marks[2][3] = {{(u8)front.stencil_write_mask, reference(front, ops.stencil_zpass_front), (u8)front.stencil_mask},
                          {(u8)back.stencil_write_mask, reference(back, two ? ops.stencil_zpass_back : ops.stencil_zpass_front), (u8)back.stencil_mask}};
        memcpy(all.marks, marks, sizeof marks);
    }
}

void state_set(const AmdGpu::Regs &registers, const Pass &pass) {
    static State last;
    State state;
    memset(&state, 0, sizeof state);
    const AmdGpu::ViewportBounds &port = registers.viewports[0];
    DkViewport &view = state.view;
    view = {0, 0, 16384, 16384, 0, 1};
    bool upside_down = false;
    if (!registers.IsClipDisabled()) {
        view.x = port.xoffset - port.xscale;
        view.width = 2 * port.xscale;
        view.y = port.yoffset - fabsf(port.yscale);
        view.height = 2 * fabsf(port.yscale);
        upside_down = port.yscale > 0;
    }
    float scale = registers.viewport_control.zscale_enable ? port.zscale : 1, offset = registers.viewport_control.zoffset_enable ? port.zoffset : 0;
    bool symmetric = registers.clipper_control.clip_space == AmdGpu::ClipSpace::MinusWToW;
    view.near = std::clamp(symmetric ? offset - scale : offset, 0.0f, 1.0f);
    view.far = std::clamp(offset + scale, 0.0f, 1.0f);
    state.upside_down = upside_down;
    s32 left = std::max<s32>(registers.screen_scissor.top_left_x, 0), top = std::max<s32>(registers.screen_scissor.top_left_y, 0), right = registers.screen_scissor.bottom_right_x, bottom = registers.screen_scissor.bottom_right_y;
    s32 shift_x = registers.window_scissor.window_offset_disable ? 0 : registers.window_offset.window_x_offset, shift_y = registers.window_scissor.window_offset_disable ? 0 : registers.window_offset.window_y_offset;
    auto cut = [&](const AmdGpu::ViewportScissor &area, s32 x, s32 y) {
        left = std::max<s32>(left, area.top_left_x + x);
        top = std::max<s32>(top, area.top_left_y + y);
        right = std::min<s32>(right, area.bottom_right_x + x);
        bottom = std::min<s32>(bottom, area.bottom_right_y + y);
    };
    cut(registers.window_scissor, shift_x, shift_y);
    cut(registers.generic_scissor, 0, 0);
    if (registers.mode_control.vport_scissor_enable) cut(registers.viewport_scissors[0], 0, 0);
    right = std::min(right, (s32)pass.width);
    bottom = std::min(bottom, (s32)pass.height);
    if (left >= right || top >= bottom) left = top = 0, right = bottom = 1;
    state.scissor = {(u32)left, (u32)top, (u32)(right - left), (u32)(bottom - top)};
    const AmdGpu::PolygonControl &polygon = registers.polygon_control;
    DkRasterizerState &raster = state.raster;
    dkRasterizerStateDefaults(&raster);
    raster.fillRectangleEnable = registers.primitive_type == PrimitiveType::RectList;
    raster.cullMode = raster.fillRectangleEnable ? DkFace_None : (DkFace)((polygon.cull_front ? 1 : 0) | (polygon.cull_back ? 2 : 0));
    raster.frontFace = polygon.front_face == AmdGpu::FrontFace::Clockwise ? DkFrontFace_CW : DkFrontFace_CCW;
    raster.provokingVertex = DkProvokingVertex_First;
    raster.depthClampEnable = !registers.clipper_control.ZclipEnable();
    if (polygon.NeedsBias()) {
        bool front = polygon.enable_polygon_offset_front;
        raster.depthBiasEnableMask = DkPolygonFlag_All;
        state.bias[0] = front ? registers.poly_offset.front_offset : registers.poly_offset.back_offset;
        state.bias[1] = registers.poly_offset.depth_bias;
        state.bias[2] = (front ? registers.poly_offset.front_scale : registers.poly_offset.back_scale) / 16;
    }
    state.restart = registers.enable_primitive_restart & 1;
    state.restart_index = state.restart ? registers.primitive_restart_index : 0;
    blend_set(state, registers, pass);
    depth_set(state, registers, pass);
    if (state_known && !memcmp(&state, &last, sizeof state)) return void(++states_kept);
    bool all = !state_known;
    u32 changed = 0;
    if (all || memcmp(&state.view, &last.view, offsetof(State, raster) - offsetof(State, view))) changed |= 1;
    if (all || memcmp(&state.raster, &last.raster, offsetof(State, color) - offsetof(State, raster))) changed |= 2;
    if (all || memcmp(&state.color, &last.color, offsetof(State, depth) - offsetof(State, color))) changed |= 4;
    if (all || memcmp(&state.depth, &last.depth, sizeof state - offsetof(State, depth))) changed |= 8;
    last = state;
    state_known = true;
    put([=](DkCmdBuf to) { state_send(to, state, changed); });
}

bool buffer_copy(Stage &stage) {
    gcn_buffer_desc ends[2] = {};
    for (size_t k = 0; k < stage.shader->buffers.size(); ++k) {
        const gcn_buffer_binding &binding = stage.shader->buffers[k];
        u32 words[4];
        if (binding.type != GCN_BUFFER_GUEST || !gcn_shader_fetch_buffer_sharp(stage.shader->shader, (u32)k, stage.flat.data(), stage.code, words)) continue;
        gcn_decode_buffer(words, &ends[binding.is_written]);
    }
    if (!ends[0].size_bytes || ends[0].size_bytes != ends[1].size_bytes) return false;
    if (images_copy(ends[1].base_address, ends[0].base_address, ends[0].size_bytes)) return true;
    meta_copy(ends[1].base_address, ends[0].base_address, ends[0].size_bytes);
    return false;
}

void clears_only(const Pass &pass) {
    bool any = pass.depth.clear;
    for (const Target &color : pass.colors) any |= color.clear;
    if (!any) return;
    pass_begin(pass);
    for (const Target &color : pass.colors)
        if (color.clear) image_touch(color.image);
    if (pass.depth.clear) image_touch(pass.depth.image);
}

void start(void) {
    if (global_store.gpu) return;
    DkMemBlockMaker about;
    dkMemBlockMakerDefaults(&about, device, 65536);
    about.flags = DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached | DkMemBlockFlags_ZeroFillInit;
    DkMemBlock memory = dkMemBlockCreate(&about);
    global_store = {dkMemBlockGetGpuAddr(memory), (u8 *)dkMemBlockGetCpuAddr(memory), 65536};
}

}

void render_draw(const GpuState *state, const Draw *draw) {
    start();
    const AmdGpu::Regs &registers = registers_of(state);
    using Mode = AmdGpu::ColorControl::OperationMode;
    Mode mode = registers.color_control.mode;
    if (mode == Mode::FmaskDecompress || mode == Mode::Resolve) return void(++skipped[SKIP_MODE]);
    static Pass pass;
    if (!targets_find(state, pass)) return void(++skipped[SKIP_TARGET]);
    if (mode == Mode::EliminateFastClear) return clears_only(pass);
    if (registers.stage_enable.gs_en || registers.stage_enable.hs_en) return clears_only(pass), void(++skipped[SKIP_STAGES]);
    if (!draw->indirect && !draw->count) return clears_only(pass), void(++skipped[SKIP_EMPTY]);
    static Stage stages[2];
    static Bound bounds[2];
    bool pixels = registers.ps_program.Address<u64>() != 0;
    stages[1].shader = nullptr;
    if (!shader_prepare(state, GCN_HW_VS, &stages[0]) || (pixels && !shader_prepare(state, GCN_HW_PS, &stages[1]))) return clears_only(pass), void(++skipped[SKIP_SHADER]);
    if (stages[1].shader && stages[1].shader->pack->idle) stages[1].shader = nullptr;
    for (u32 k = 0; k < 2; ++k) {
        bounds[k].written.clear();
        bounds[k].sampled.clear();
        if (stages[k].shader) textures_prepare(stages[k], bounds[k]);
    }
    u32 draws = draw->draws, width = draw->index_type ? 4 : 2;
    DkGpuAddr indices = 0, arguments = 0;
    u64 index_at = 0, index_size = 0;
    if (draw->indexed) {
        index_at = draw->indices + (draw->indirect ? 0 : (u64)draw->first * width);
        index_size = (u64)(draw->indirect ? draw->index_room : draw->count) * width;
        indices = guest_gpu(index_at, index_size, false);
        if (indices == DK_GPU_ADDR_INVALID) return clears_only(pass), void(++skipped[SKIP_EMPTY]);
    }
    if (draw->indirect) {
        if (draw->counter) {
            guest_wait(draw->counter, 4);
            draws = std::min(draws, *(const u32 *)draw->counter);
        }
        arguments = guest_gpu(draw->arguments, (u64)draws * (draw->stride ? draw->stride : 20), false);
        if (arguments == DK_GPU_ADDR_INVALID || !draws) return clears_only(pass), void(++skipped[SKIP_KIND]);
    }
    if (!pass_continues(pass, bounds)) pass_begin(pass);
    for (u32 k = 0; k < 2; ++k)
        if (stages[k].shader) stage_bind(state, stages[k], bounds[k], k ? DkStage_Fragment : DkStage_Vertex);
    for (const Target &color : pass.colors)
        if (color.image) hazards.image(color.image->marks, Use::Draw);
    if (pass.depth.image) hazards.image(pass.depth.image->marks, pass.depth_write || registers.depth_control.stencil_enable ? Use::Draw : Use::Sample);
    if (draw->indexed) hazards.range(index_at, index_size, false);
    if (draw->indirect) hazards.range(draw->arguments, (u64)draws * (draw->stride ? draw->stride : 20), false);
    hazards_place(draw->indirect || draw->indexed);
    state_set(registers, pass);
    const DkShader *vertex = &stages[0].shader->code, *fragment = stages[1].shader ? &stages[1].shader->code : NULL;
    DkPrimitive shape = primitive(registers.primitive_type);
    bool indexed = draw->indexed, wide = draw->index_type;
    put([=](DkCmdBuf to) {
        const DkShader *codes[2] = {vertex, fragment};
        dkCmdBufBindShaders(to, DkStageFlag_GraphicsMask, codes, fragment ? 2 : 1);
        if (indexed) dkCmdBufBindIdxBuffer(to, wide ? DkIdxFormat_Uint32 : DkIdxFormat_Uint16, indices);
    });
    if (draw->indirect) {
        u32 stride = draw->stride ? draw->stride : draw->indexed ? 20 : 16;
        put([=](DkCmdBuf to) {
            for (u32 k = 0; k < draws; ++k) {
                if (indexed) dkCmdBufDrawIndexedIndirect(to, shape, arguments + (u64)k * stride);
                else dkCmdBufDrawIndirect(to, shape, arguments + (u64)k * stride);
            }
        });
    } else {
        u32 count = draw->count, instances = draw->instances;
        put([=](DkCmdBuf to) {
            if (indexed) dkCmdBufDrawIndexed(to, shape, count, instances, 0, 0, 0);
            else dkCmdBufDraw(to, shape, count, instances, 0, 0);
        });
    }
    gpu_stamp(stages[1].shader ? stages[1].shader->pack->hash : stages[0].shader->pack->hash, stages[1].shader ? 0 : 1, pass.width, pass.height);
    ++drawn;
    for (const Target &color : pass.colors)
        if (color.image) image_touch(color.image);
    if (pass.depth.image && (pass.depth_write || pass.depth.clear || registers.depth_control.stencil_enable)) image_touch(pass.depth.image);
    for (const Bound &bound : bounds)
        for (Image *image : bound.written) image_touch(image);
}

void render_dispatch(const GpuState *state, const u32 *groups, u64 arguments) {
    start();
    if (groups && (!groups[0] || !groups[1] || !groups[2])) return;
    static Stage stage;
    static Bound bound;
    if (!shader_prepare(state, GCN_HW_CS, &stage)) return void(++skipped[SKIP_SHADER]);
    bool copies = gpu_shader_copies(stage.shader->info.pgm_hash);
    if (copies && buffer_copy(stage)) return;
    bound.written.clear();
    bound.sampled.clear();
    textures_prepare(stage, bound);
    for (size_t k = 0; k < stage.shader->buffers.size(); ++k) {
        const gcn_buffer_binding &binding = stage.shader->buffers[k];
        u32 words[4];
        gcn_buffer_desc about;
        if (binding.type != GCN_BUFFER_GUEST || !gcn_shader_fetch_buffer_sharp(stage.shader->shader, (u32)k, stage.flat.data(), stage.code, words)) continue;
        gcn_decode_buffer(words, &about);
        if (binding.is_written && !copies && !stage.shader->info.has_bitwise_xor) meta_clear(about.base_address, about.size_bytes, 0);
        if (binding.is_read && about.size_bytes >= 65536 && about.size_bytes <= 64u << 20) images_flush(about.base_address, about.size_bytes);
    }
    DkGpuAddr indirect = 0;
    if (!groups && (indirect = guest_gpu(arguments, 12, false)) == DK_GPU_ADDR_INVALID) return void(++skipped[SKIP_KIND]);
    stage_bind(state, stage, bound, DkStage_Compute);
    if (!groups) hazards.range(arguments, 12, false);
    hazards_place(!groups);
    const DkShader *code = &stage.shader->code;
    const u32 *size = stage.shader->info.workgroup_size;
    u32 counts[3] = {};
    for (u32 k = 0; k < 3 && groups; ++k) counts[k] = groups[3] >> 5 & 1 ? (groups[k] + size[k] - 1) / size[k] : groups[k];
    u32 x = counts[0], y = counts[1], z = counts[2];
    put([=](DkCmdBuf to) {
        dkCmdBufBindShaders(to, DkStageFlag_Compute, &code, 1);
        if (x) dkCmdBufDispatchCompute(to, x, y, z);
        else dkCmdBufDispatchComputeIndirect(to, indirect);
    });
    gpu_stamp(stage.shader->pack->hash, 6, x * size[0], y * size[1]);
    ++dispatched;
    for (Image *image : bound.written) image_touch(image);
}

void render_present(const Screen *screen) {
    ++frame_number;
    frame_end(screen);
    gpu_watch();
    static u64 every = option("PRINT_EVERY", 300);
    if (frame_number % every) return;
    say("frame %llu: %llu draws, %llu dispatches; skipped: shader %llu, target %llu, stages %llu, kind %llu, empty %llu, mode %llu", frame_number, drawn, dispatched, skipped[SKIP_SHADER], skipped[SKIP_TARGET], skipped[SKIP_STAGES],
        skipped[SKIP_KIND], skipped[SKIP_EMPTY], skipped[SKIP_MODE]);
    say("waits: %llu of %llu calls had to wait; %llu states kept, %llu waits for the recorder, %llu constants copied by the GPU", hazards.placed, hazards.asked, states_kept, stream_waits(), constants_copied);
    render_print();
}
