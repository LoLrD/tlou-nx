#include "metal.h"

#include <string>
#include <string.h>
#include <sys/stat.h>
#include <unordered_map>

namespace {

using AmdGpu::PrimitiveType;

struct Target {
    Image *image;
    id<MTLTexture> texture;
    MTLPixelFormat format;
    bool clear;
    MTLClearColor color;
};

struct Pass {
    Target colors[8], depth;
    bool stencil, depth_write;
    double clear_depth;
    u32 clear_stencil, width, height;
};

struct PipelineKey {
    u64 vertex, fragment;
    u32 formats[8], blends[8], depth, masks, kind;
    bool operator==(const PipelineKey &other) const { return !memcmp(this, &other, sizeof *this); }
};

struct KeyHash {
    size_t operator()(const PipelineKey &key) const {
        u64 hash = 0xCBF29CE484222325ull;
        for (size_t k = 0; k < sizeof key / 4; ++k) hash = (hash ^ ((const u32 *)&key)[k]) * 0x100000001B3ull;
        return hash;
    }
};

struct Bound {
    id<MTLTexture> textures[128];
    std::vector<Image *> written, sampled;
};

enum { KIND_PLAIN, KIND_CAPTURE, KIND_EXPAND };

std::unordered_map<PipelineKey, id<MTLRenderPipelineState>, KeyHash> pipelines;
std::unordered_map<u64, id<MTLDepthStencilState>> depth_states;
id<MTLRenderCommandEncoder> encoder;
id<MTLTexture> attached[9];
u64 attached_batch, attached_since, skipped[16], drawn, dispatched, shots;
u64 scene_since;
id<MTLBuffer> global_store, fault_store, zeros;
Hazards hazards;
Marks global_marks;

enum { SKIP_SHADER, SKIP_TARGET, SKIP_PIPELINE, SKIP_STAGES, SKIP_KIND, SKIP_EMPTY, SKIP_MODE };

id<MTLRenderCommandEncoder> current(void);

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

MTLClearColor clear_color(const AmdGpu::ColorBuffer &target) {
    u32 a = target.clear_word0, b = target.clear_word1;
    bool real = target.GetNumberFmt() == AmdGpu::NumberFormat::Float;
    switch (target.GetDataFmt()) {
    case AmdGpu::DataFormat::Format8_8_8_8: return MTLClearColorMake((a & 255) / 255.0, (a >> 8 & 255) / 255.0, (a >> 16 & 255) / 255.0, (a >> 24) / 255.0);
    case AmdGpu::DataFormat::Format2_10_10_10: return MTLClearColorMake((a & 1023) / 1023.0, (a >> 10 & 1023) / 1023.0, (a >> 20 & 1023) / 1023.0, (a >> 30) / 3.0);
    case AmdGpu::DataFormat::Format10_11_11: return MTLClearColorMake(small(a & 0x7FF, 6), small(a >> 11 & 0x7FF, 6), small(a >> 22, 5), 1);
    case AmdGpu::DataFormat::Format16_16_16_16:
        return real ? MTLClearColorMake(half(a), half(a >> 16), half(b), half(b >> 16)) : MTLClearColorMake((a & 0xFFFF) / 65535.0, (a >> 16) / 65535.0, (b & 0xFFFF) / 65535.0, (b >> 16) / 65535.0);
    case AmdGpu::DataFormat::Format16_16: return real ? MTLClearColorMake(half(a), half(a >> 16), 0, 1) : MTLClearColorMake((a & 0xFFFF) / 65535.0, (a >> 16) / 65535.0, 0, 1);
    case AmdGpu::DataFormat::Format16: return MTLClearColorMake(real ? half(a) : (a & 0xFFFF) / 65535.0, 0, 0, 1);
    case AmdGpu::DataFormat::Format8: return MTLClearColorMake((a & 255) / 255.0, 0, 0, 1);
    case AmdGpu::DataFormat::Format8_8: return MTLClearColorMake((a & 255) / 255.0, (a >> 8 & 255) / 255.0, 0, 1);
    case AmdGpu::DataFormat::Format32: {
        float value;
        memcpy(&value, &a, 4);
        return MTLClearColorMake(value, 0, 0, 1);
    }
    default: return MTLClearColorMake(0, 0, 0, 0);
    }
}

MTLBlendFactor factor(AmdGpu::BlendControl::BlendFactor value) {
    using F = AmdGpu::BlendControl::BlendFactor;
    switch (value) {
    case F::Zero: return MTLBlendFactorZero;
    case F::SrcColor: return MTLBlendFactorSourceColor;
    case F::OneMinusSrcColor: return MTLBlendFactorOneMinusSourceColor;
    case F::SrcAlpha: return MTLBlendFactorSourceAlpha;
    case F::OneMinusSrcAlpha: return MTLBlendFactorOneMinusSourceAlpha;
    case F::DstAlpha: return MTLBlendFactorDestinationAlpha;
    case F::OneMinusDstAlpha: return MTLBlendFactorOneMinusDestinationAlpha;
    case F::DstColor: return MTLBlendFactorDestinationColor;
    case F::OneMinusDstColor: return MTLBlendFactorOneMinusDestinationColor;
    case F::SrcAlphaSaturate: return MTLBlendFactorSourceAlphaSaturated;
    case F::ConstantColor: return MTLBlendFactorBlendColor;
    case F::OneMinusConstantColor: return MTLBlendFactorOneMinusBlendColor;
    case F::Src1Color: return MTLBlendFactorSource1Color;
    case F::InvSrc1Color: return MTLBlendFactorOneMinusSource1Color;
    case F::Src1Alpha: return MTLBlendFactorSource1Alpha;
    case F::InvSrc1Alpha: return MTLBlendFactorOneMinusSource1Alpha;
    case F::ConstantAlpha: return MTLBlendFactorBlendAlpha;
    case F::OneMinusConstantAlpha: return MTLBlendFactorOneMinusBlendAlpha;
    default: return MTLBlendFactorOne;
    }
}

MTLBlendOperation operation(AmdGpu::BlendControl::BlendFunc value) {
    static const MTLBlendOperation all[8] = {MTLBlendOperationAdd, MTLBlendOperationSubtract, MTLBlendOperationMin, MTLBlendOperationMax, MTLBlendOperationReverseSubtract};
    return all[(u32)value];
}

MTLStencilOperation stencil(AmdGpu::StencilFunc value) {
    using S = AmdGpu::StencilFunc;
    switch (value) {
    case S::Zero: return MTLStencilOperationZero;
    case S::Ones: case S::ReplaceTest: case S::ReplaceOp: return MTLStencilOperationReplace;
    case S::AddClamp: return MTLStencilOperationIncrementClamp;
    case S::SubClamp: return MTLStencilOperationDecrementClamp;
    case S::Invert: return MTLStencilOperationInvert;
    case S::AddWrap: return MTLStencilOperationIncrementWrap;
    case S::SubWrap: return MTLStencilOperationDecrementWrap;
    default: return MTLStencilOperationKeep;
    }
}

void textures_prepare(Stage &stage, Bound &bound) {
    for (size_t k = 0; k < stage.shader->images.size(); ++k) {
        const gcn_image_binding &binding = stage.shader->images[k];
        u32 words[8];
        Place place = gcn_shader_fetch_image_sharp(stage.shader->shader, (u32)k, stage.flat.data(), words) ? image_of(words, binding.is_storage) : Place{};
        Image *image = place.image;
        for (u32 level = 0; level < binding.num_bindings; ++level) {
            u32 slot = binding.msl_texture + level;
            if (slot >= 128) continue;
            id<MTLTexture> texture = image ? image_view(place, words, binding, level) : nil;
            bound.textures[slot] = texture ? texture : image_null(binding);
        }
        if (!image) continue;
        (binding.is_storage ? bound.written : bound.sampled).push_back(image);
    }
}

template <typename Set>
void buffers_bind(const GpuState *state, Stage &stage, id<MTLCommandEncoder> where, bool compute, Set set) {
    Built *shader = stage.shader;
    gcn_push_data push = {};
    const AmdGpu::Regs &registers = registers_of(state);
    const AmdGpu::ViewportBounds &port = registers.viewports[0];
    push.xoffset = registers.viewport_control.xoffset_enable ? port.xoffset : 0;
    push.xscale = registers.viewport_control.xscale_enable ? port.xscale : 1;
    push.yoffset = registers.viewport_control.yoffset_enable ? port.yoffset : 0;
    push.yscale = registers.viewport_control.yscale_enable ? port.yscale : 1;
    push.point_size = 1;
    std::vector<u64> table(shader->info.msl_argument_buffer >= 0 ? shader->info.msl_argument_buffer_entries : 0, zeros.gpuAddress);
    MTLResourceUsage usage = MTLResourceUsageRead | MTLResourceUsageWrite;
    for (size_t k = 0; k < shader->buffers.size(); ++k) {
        const gcn_buffer_binding &binding = shader->buffers[k];
        Span span = {zeros, 0, 0};
        switch (binding.type) {
        case GCN_BUFFER_GUEST: {
            u32 words[4];
            gcn_buffer_desc about;
            if (!gcn_shader_fetch_buffer_sharp(shader->shader, (u32)k, stage.flat.data(), stage.code, words)) break;
            gcn_decode_buffer(words, &about);
            Span found = about.size_bytes ? guest_span(about.base_address) : Span{};
            if (!found.buffer) break;
            span = found;
            u32 size = about.size_bytes < found.room ? about.size_bytes : (u32)found.room;
            if (binding.buffer_slot < GCN_MAX_BUFFERS) push.buf_sizes[binding.buffer_slot] = size;
            if (binding.is_written) guest_written(about.base_address, size), hazards.range(about.base_address, size, true);
            if (binding.is_read || !binding.is_written) hazards.range(about.base_address, size, false);
            break;
        }
        case GCN_BUFFER_FLATBUF: span = upload(stage.flat.data(), stage.flat.size() * 4); break;
        case GCN_BUFFER_GDS: span = {global_store, 0, 65536}, hazards.image(global_marks, Use::Store); break;
        case GCN_BUFFER_BDA_PAGETABLE:
            span = guest_pages();
            use_guest_memory(where, compute);
            hazards.everything(compute);
            break;
        case GCN_BUFFER_FAULT_BUFFER: span = {fault_store, 0, 0}; break;
        case GCN_BUFFER_CLIP_PLANES: span = upload(&registers.clip_user_data[0], 96); break;
        default: break;
        }
        for (u32 n = 0; n < binding.num_msl_buffers; ++n) set(span.buffer, span.offset, binding.msl_buffers[n]);
        if (binding.msl_arg_index != ~0u) {
            table[binding.msl_arg_index] = span.buffer.gpuAddress + span.offset;
            if (compute) [(id<MTLComputeCommandEncoder>)where useResource:span.buffer usage:usage];
            else [(id<MTLRenderCommandEncoder>)where useResource:span.buffer usage:usage stages:MTLRenderStageVertex | MTLRenderStageFragment];
        }
    }
    if (shader->info.msl_argument_buffer >= 0) {
        Span span = upload(table.data(), table.size() * 8);
        set(span.buffer, span.offset, (u32)shader->info.msl_argument_buffer);
    }
    if (shader->info.msl_push_constant_buffer >= 0) {
        u8 block[(sizeof push + 15) & ~15ull] = {};
        memcpy(block, &push, sizeof push);
        Span span = upload(block, sizeof block);
        set(span.buffer, span.offset, (u32)shader->info.msl_push_constant_buffer);
    }
}

id<MTLSamplerState> sampler_at(Stage &stage, size_t k) {
    u32 words[4] = {};
    gcn_shader_fetch_sampler_sharp(stage.shader->shader, (u32)k, stage.flat.data(), words);
    return sampler_of(words, stage.shader->samplers[k].is_depth);
}

bool targets_find(const GpuState *state, Pass &pass) {
    const AmdGpu::Regs &registers = registers_of(state);
    pass = {};
    u32 width = registers.screen_scissor.GetWidth(), height = registers.screen_scissor.GetHeight();
    width = MIN(width, registers.generic_scissor.GetWidth());
    height = MIN(height, registers.generic_scissor.GetHeight());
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
        out.texture = target_view(place, out.format, target.BaseSlice());
        if (target.info.fast_clear && target.CmaskAddress()) {
            meta_register(target.CmaskAddress());
            out.clear = meta_take(target.CmaskAddress());
            out.color = clear_color(target);
        }
        pass.width = MIN(pass.width, MAX(image->surface.width >> place.level, 1u));
        pass.height = MIN(pass.height, MAX(image->surface.height >> place.level, 1u));
        any = true;
    }
    if (registers.depth_buffer.DepthValid() && (registers.depth_control.depth_enable || registers.depth_control.stencil_enable || registers.depth_render_control.depth_clear_enable)) {
        Image *image = image_depth(registers, any ? pass.width : width, any ? pass.height : height);
        if (image) {
            pass.depth.image = image;
            pass.depth.format = image->format;
            pass.depth.texture = target_view({image, 0}, image->format, registers.depth_view.slice_start);
            pass.stencil = image->format == MTLPixelFormatDepth32Float_Stencil8;
            pass.depth_write = registers.depth_control.depth_write_enable && !registers.depth_view.z_read_only;
            pass.clear_depth = registers.depth_clear;
            pass.clear_stencil = registers.stencil_clear & 255;
            if (registers.depth_buffer.z_info.tile_surface_enable && registers.depth_htile_data_base.address) {
                meta_register(registers.depth_htile_data_base.GetAddress());
                pass.depth.clear = meta_take(registers.depth_htile_data_base.GetAddress());
            }
            pass.depth.clear |= registers.depth_render_control.depth_clear_enable && registers.depth_control.depth_enable && pass.depth_write;
            pass.width = MIN(pass.width, image->surface.width);
            pass.height = MIN(pass.height, image->surface.height);
            any = true;
        }
    }
    return any;
}

bool pass_continues(const Pass &pass, const Bound *bounds) {
    if (!encoder || encoder != current() || attached_batch != batch_number) return false;
    for (u32 k = 0; k < 8; ++k)
        if (pass.colors[k].texture != attached[k] || pass.colors[k].clear) return false;
    if (pass.depth.texture != attached[8] || pass.depth.clear) return false;
    for (u32 stage = 0; stage < 2; ++stage)
        for (Image *image : bounds[stage].sampled) {
            for (u32 k = 0; k < 8; ++k)
                if (pass.colors[k].image == image) return false;
            if (pass.depth.image == image && image->order > attached_since) return false;
        }
    return true;
}

void pass_save(void) {
    static const char *chosen = option_text(SET_SHOT_FOLDER);
    static u32 number;
    if (!chosen) return;
    std::string folder = std::string(chosen) + "/frame";
    mkdir(folder.c_str(), 0755);
    for (u32 k = 0; k < 9; ++k) {
        if (!attached[k]) continue;
        char name[128];
        snprintf(name, sizeof name, "/%03u-%s%u-%lux%lu-f%lu.png", number, k == 8 ? "depth" : "color", k, (unsigned long)attached[k].width, (unsigned long)attached[k].height, (unsigned long)attached[k].pixelFormat);
        image_save(attached[k], false, (folder + name).c_str());
    }
    say("pass %u ends, %llu draws so far", number, drawn);
    ++number;
}

void outputs_save(u64 hash, const Bound &bound) {
    static const char *chosen = option_text(SET_SHOT_FOLDER);
    static u32 number;
    if (!chosen) return;
    std::string folder = std::string(chosen) + "/computed";
    mkdir(folder.c_str(), 0755);
    for (Image *image : bound.written) {
        if (image->surface.volume || image->surface.width < 120) continue;
        char name[128];
        snprintf(name, sizeof name, "/%03u-%08llx-%ux%u-%llx.png", number, hash, image->surface.width, image->surface.height, image->address);
        image_save(image->texture, false, (folder + name).c_str());
    }
    ++number;
}

void pass_begin(const Pass &pass) {
    if (watched_frame == frame_number && encoder) pass_save();
    MTLRenderPassDescriptor *about = [MTLRenderPassDescriptor new];
    for (u32 k = 0; k < 8; ++k) {
        attached[k] = pass.colors[k].texture;
        if (!attached[k]) continue;
        about.colorAttachments[k].texture = attached[k];
        about.colorAttachments[k].loadAction = pass.colors[k].clear ? MTLLoadActionClear : MTLLoadActionLoad;
        about.colorAttachments[k].clearColor = pass.colors[k].color;
        about.colorAttachments[k].storeAction = MTLStoreActionStore;
    }
    attached[8] = pass.depth.texture;
    if (attached[8]) {
        about.depthAttachment.texture = attached[8];
        about.depthAttachment.loadAction = pass.depth.clear ? MTLLoadActionClear : MTLLoadActionLoad;
        about.depthAttachment.clearDepth = pass.clear_depth;
        about.depthAttachment.storeAction = MTLStoreActionStore;
        if (pass.stencil) {
            about.stencilAttachment.texture = attached[8];
            about.stencilAttachment.loadAction = pass.depth.clear ? MTLLoadActionClear : MTLLoadActionLoad;
            about.stencilAttachment.clearStencil = pass.clear_stencil;
            about.stencilAttachment.storeAction = MTLStoreActionStore;
        }
    }
    if (watched_frame == frame_number) {
        for (u32 k = 0; k < 9; ++k) {
            const Target &target = k == 8 ? pass.depth : pass.colors[k];
            if (target.image) say("    target %u: %#llx %ux%u of %ux%u format %lu tile %u, clear %d, order %llu", k, target.image->address, pass.width, pass.height, target.image->surface.width, target.image->surface.height, (unsigned long)target.format, target.image->surface.tile_mode, target.clear, target.image->order);
        }
    }
    encoder = render_encoder(about);
    attached_batch = batch_number;
    attached_since = work_order;
}

MTLPrimitiveType primitive(PrimitiveType type) {
    switch (type) {
    case PrimitiveType::PointList: return MTLPrimitiveTypePoint;
    case PrimitiveType::LineList: return MTLPrimitiveTypeLine;
    case PrimitiveType::LineStrip: case PrimitiveType::LineLoop: return MTLPrimitiveTypeLineStrip;
    case PrimitiveType::TriangleStrip: case PrimitiveType::QuadStrip: return MTLPrimitiveTypeTriangleStrip;
    default: return MTLPrimitiveTypeTriangle;
    }
}

MTLPrimitiveTopologyClass topology(MTLPrimitiveType type) {
    return type == MTLPrimitiveTypePoint ? MTLPrimitiveTopologyClassPoint : type == MTLPrimitiveTypeTriangle || type == MTLPrimitiveTypeTriangleStrip ? MTLPrimitiveTopologyClassTriangle : MTLPrimitiveTopologyClassLine;
}

id<MTLRenderPipelineState> pipeline(const AmdGpu::Regs &registers, const Pass &pass, Built *vertex, Built *fragment, u32 kind, MTLPrimitiveTopologyClass shape) {
    PipelineKey key = {};
    key.vertex = vertex->number;
    key.fragment = fragment ? fragment->number : 0;
    key.kind = kind | (u32)shape << 8;
    key.depth = (u32)pass.depth.format;
    for (u32 k = 0; k < 8; ++k) {
        if (!pass.colors[k].texture) continue;
        key.formats[k] = (u32)pass.colors[k].format;
        memcpy(&key.blends[k], &registers.blend_control[k], 4);
        key.masks |= (registers.color_target_mask.GetMask(k) & registers.color_shader_mask.GetMask(k)) << 4 * k;
    }
    auto found = pipelines.find(key);
    if (found != pipelines.end()) return found->second;
    MTLRenderPipelineDescriptor *about = [MTLRenderPipelineDescriptor new];
    about.vertexFunction = kind == KIND_CAPTURE ? vertex->capture : kind == KIND_EXPAND ? vertex->expand : vertex->function;
    about.rasterizationEnabled = kind != KIND_CAPTURE;
    about.inputPrimitiveTopology = shape;
    if (kind != KIND_CAPTURE && fragment) about.fragmentFunction = fragment->function;
    for (u32 k = 0; k < 8; ++k) {
        if (!key.formats[k]) continue;
        MTLRenderPipelineColorAttachmentDescriptor *color = about.colorAttachments[k];
        color.pixelFormat = (MTLPixelFormat)key.formats[k];
        const AmdGpu::ColorBuffer &target = registers.color_buffers[k];
        AmdGpu::CompMapping order = target.Swizzle();
        u32 given = key.masks >> 4 * k & 15, mask = 0;
        AmdGpu::CompSwizzle from[4] = {order.r, order.g, order.b, order.a};
        for (u32 n = 0; n < 4; ++n)
            if ((u32)from[n] >= 4 && given >> ((u32)from[n] - 4) & 1) mask |= 8 >> n;
        color.writeMask = given == 15 ? MTLColorWriteMaskAll : (MTLColorWriteMask)mask;
        const AmdGpu::BlendControl &blend = registers.blend_control[k];
        AmdGpu::NumberFormat number = target.GetNumberFmt();
        if (!blend.enable || number == AmdGpu::NumberFormat::Uint || number == AmdGpu::NumberFormat::Sint || target.info.blend_bypass) continue;
        color.blendingEnabled = YES;
        color.sourceRGBBlendFactor = factor(blend.color_src_factor);
        color.destinationRGBBlendFactor = factor(blend.color_dst_factor);
        color.rgbBlendOperation = operation(blend.color_func);
        color.sourceAlphaBlendFactor = factor(blend.separate_alpha_blend ? blend.alpha_src_factor : blend.color_src_factor);
        color.destinationAlphaBlendFactor = factor(blend.separate_alpha_blend ? blend.alpha_dst_factor : blend.color_dst_factor);
        color.alphaBlendOperation = operation(blend.separate_alpha_blend ? blend.alpha_func : blend.color_func);
    }
    about.depthAttachmentPixelFormat = pass.depth.format;
    if (pass.stencil) about.stencilAttachmentPixelFormat = pass.depth.format;
    NSError *error = nil;
    id<MTLRenderPipelineState> made = about.vertexFunction ? [device newRenderPipelineStateWithDescriptor:about error:&error] : nil;
    static u32 told;
    if (!made && told++ < 12) say("Metal refused a pipeline, kind %u, shaders %llu and %llu: %.400s", kind, key.vertex, key.fragment, error.localizedDescription.UTF8String);
    if (made) library_save(about);
    pipelines[key] = made;
    return made;
}

void depth_set(const AmdGpu::Regs &registers, const Pass &pass) {
    const AmdGpu::DepthControl &control = registers.depth_control;
    u32 raw[3];
    memcpy(&raw[0], &control, 4);
    memcpy(&raw[1], &registers.stencil_control, 4);
    raw[2] = registers.stencil_ref_front.stencil_mask | registers.stencil_ref_front.stencil_write_mask << 8 | registers.stencil_ref_back.stencil_mask << 16 | (u32)registers.stencil_ref_back.stencil_write_mask << 24;
    if (!pass.depth.texture) raw[0] = raw[1] = raw[2] = 0;
    if (pass.depth.texture && !pass.depth_write) raw[0] &= ~4u;
    u64 key = ((raw[0] * 0x9E3779B97F4A7C15ull) ^ raw[1]) * 0x9E3779B97F4A7C15ull ^ raw[2];
    __strong id<MTLDepthStencilState> &have = depth_states[key];
    if (!have) {
        MTLDepthStencilDescriptor *about = [MTLDepthStencilDescriptor new];
        if (raw[0] & 2) {
            about.depthCompareFunction = (MTLCompareFunction)control.depth_func;
            about.depthWriteEnabled = raw[0] >> 2 & 1;
        }
        if (raw[0] & 1 && pass.stencil) {
            MTLStencilDescriptor *front = [MTLStencilDescriptor new];
            front.stencilCompareFunction = (MTLCompareFunction)control.stencil_ref_func;
            front.stencilFailureOperation = stencil(registers.stencil_control.stencil_fail_front);
            front.depthStencilPassOperation = stencil(registers.stencil_control.stencil_zpass_front);
            front.depthFailureOperation = stencil(registers.stencil_control.stencil_zfail_front);
            front.readMask = registers.stencil_ref_front.stencil_mask;
            front.writeMask = registers.stencil_ref_front.stencil_write_mask;
            about.frontFaceStencil = front;
            about.backFaceStencil = front;
            if (control.backface_enable) {
                MTLStencilDescriptor *back = [MTLStencilDescriptor new];
                back.stencilCompareFunction = (MTLCompareFunction)control.stencil_bf_func;
                back.stencilFailureOperation = stencil(registers.stencil_control.stencil_fail_back);
                back.depthStencilPassOperation = stencil(registers.stencil_control.stencil_zpass_back);
                back.depthFailureOperation = stencil(registers.stencil_control.stencil_zfail_back);
                back.readMask = registers.stencil_ref_back.stencil_mask;
                back.writeMask = registers.stencil_ref_back.stencil_write_mask;
                about.backFaceStencil = back;
            }
        }
        have = [device newDepthStencilStateWithDescriptor:about];
    }
    [encoder setDepthStencilState:have];
    auto reference = [](const AmdGpu::StencilRefMask &mask, AmdGpu::StencilFunc function) -> u32 { return function == AmdGpu::StencilFunc::ReplaceOp ? mask.stencil_op_val : function == AmdGpu::StencilFunc::Ones ? 255 : mask.stencil_test_val; };
    [encoder setStencilFrontReferenceValue:reference(registers.stencil_ref_front, registers.stencil_control.stencil_zpass_front)
                        backReferenceValue:reference(control.backface_enable ? registers.stencil_ref_back : registers.stencil_ref_front, control.backface_enable ? registers.stencil_control.stencil_zpass_back : registers.stencil_control.stencil_zpass_front)];
}

void state_set(const AmdGpu::Regs &registers, const Pass &pass) {
    const AmdGpu::ViewportBounds &port = registers.viewports[0];
    MTLViewport view = {0, 0, 16384, 16384, 0, 1};
    if (!registers.IsClipDisabled()) {
        view.originX = port.xoffset - port.xscale;
        view.width = 2 * port.xscale;
        view.originY = port.yscale < 0 ? port.yoffset + port.yscale : port.yoffset - port.yscale;
        view.height = 2 * fabsf(port.yscale);
    }
    float scale = registers.viewport_control.zscale_enable ? port.zscale : 1, offset = registers.viewport_control.zoffset_enable ? port.zoffset : 0;
    bool symmetric = registers.clipper_control.clip_space == AmdGpu::ClipSpace::MinusWToW;
    view.znear = MIN(MAX(symmetric ? offset - scale : offset, 0.0f), 1.0f);
    view.zfar = MIN(MAX(offset + scale, 0.0f), 1.0f);
    [encoder setViewport:view];
    s32 left = MAX(registers.screen_scissor.top_left_x, 0), top = MAX(registers.screen_scissor.top_left_y, 0), right = registers.screen_scissor.bottom_right_x, bottom = registers.screen_scissor.bottom_right_y;
    s32 shift_x = registers.window_scissor.window_offset_disable ? 0 : registers.window_offset.window_x_offset, shift_y = registers.window_scissor.window_offset_disable ? 0 : registers.window_offset.window_y_offset;
    auto cut = [&](const AmdGpu::ViewportScissor &area, s32 x, s32 y) {
        left = MAX(left, area.top_left_x + x);
        top = MAX(top, area.top_left_y + y);
        right = MIN(right, area.bottom_right_x + x);
        bottom = MIN(bottom, area.bottom_right_y + y);
    };
    cut(registers.window_scissor, shift_x, shift_y);
    cut(registers.generic_scissor, 0, 0);
    if (registers.mode_control.vport_scissor_enable) cut(registers.viewport_scissors[0], 0, 0);
    right = MIN(right, (s32)pass.width);
    bottom = MIN(bottom, (s32)pass.height);
    if (left >= right || top >= bottom) left = top = 0, right = bottom = 1;
    [encoder setScissorRect:{(NSUInteger)left, (NSUInteger)top, (NSUInteger)(right - left), (NSUInteger)(bottom - top)}];
    const AmdGpu::PolygonControl &polygon = registers.polygon_control;
    bool rectangle = registers.primitive_type == PrimitiveType::RectList;
    [encoder setCullMode:rectangle ? MTLCullModeNone : polygon.cull_back ? MTLCullModeBack : polygon.cull_front ? MTLCullModeFront : MTLCullModeNone];
    [encoder setFrontFacingWinding:(polygon.front_face == AmdGpu::FrontFace::Clockwise) != (port.yscale > 0) ? MTLWindingClockwise : MTLWindingCounterClockwise];
    [encoder setDepthClipMode:registers.clipper_control.ZclipEnable() ? MTLDepthClipModeClip : MTLDepthClipModeClamp];
    [encoder setTriangleFillMode:MTLTriangleFillModeFill];
    if (polygon.NeedsBias()) {
        bool front = polygon.enable_polygon_offset_front;
        [encoder setDepthBias:front ? registers.poly_offset.front_offset : registers.poly_offset.back_offset slopeScale:(front ? registers.poly_offset.front_scale : registers.poly_offset.back_scale) / 16 clamp:registers.poly_offset.depth_bias];
    } else {
        [encoder setDepthBias:0 slopeScale:0 clamp:0];
    }
    [encoder setBlendColorRed:registers.blend_constants[0] green:registers.blend_constants[1] blue:registers.blend_constants[2] alpha:registers.blend_constants[3]];
    depth_set(registers, pass);
}

Span index_convert(PrimitiveType type, const Draw *draw, u32 *count) {
    const u8 *from = (const u8 *)draw->indices + (u64)draw->first * (draw->index_type ? 4 : 2);
    auto at = [&](u32 k) -> u32 { return !draw->indexed ? k : draw->index_type ? ((const u32 *)from)[k] : ((const u16 *)from)[k]; };
    u32 made = type == PrimitiveType::QuadList ? draw->count / 4 * 6 : draw->count < 3 ? 0 : (draw->count - 2) * 3;
    u32 *to;
    Span span = upload_room(made ? made * 4 : 4, (u8 **)&to);
    static const u8 quad[6] = {0, 1, 2, 0, 2, 3};
    if (draw->indexed) guest_wait((u64)from, (u64)draw->count * (draw->index_type ? 4 : 2));
    for (u32 k = 0; k < made; ++k) to[k] = type == PrimitiveType::QuadList ? at(k / 6 * 4 + quad[k % 6]) : at(k % 3 ? k / 3 + k % 3 : 0);
    *count = made;
    return span;
}

void stage_bind(const GpuState *state, Stage &stage, const Bound &bound, bool fragment) {
    id<MTLRenderCommandEncoder> to = encoder;
    buffers_bind(state, stage, to, false, [&](id<MTLBuffer> buffer, u64 offset, u32 slot) {
        if (fragment) [to setFragmentBuffer:buffer offset:offset atIndex:slot];
        else [to setVertexBuffer:buffer offset:offset atIndex:slot];
    });
    for (u32 k = 0; k < stage.shader->info.msl_num_textures && k < 128; ++k) {
        if (!bound.textures[k]) continue;
        if (fragment) [to setFragmentTexture:bound.textures[k] atIndex:k];
        else [to setVertexTexture:bound.textures[k] atIndex:k];
    }
    for (size_t k = 0; k < stage.shader->samplers.size(); ++k) {
        u32 slot = stage.shader->samplers[k].msl_sampler;
        if (slot >= 16) continue;
        if (fragment) [to setFragmentSamplerState:sampler_at(stage, k) atIndex:slot];
        else [to setVertexSamplerState:sampler_at(stage, k) atIndex:slot];
    }
}

bool rectangles(const GpuState *state, const Pass &pass, Stage *stages, const Draw *draw) {
    const AmdGpu::Regs &registers = registers_of(state);
    Built *vertex = stages[0].shader, *fragment = stages[1].shader;
    id<MTLRenderPipelineState> capture = pipeline(registers, pass, vertex, nullptr, KIND_CAPTURE, MTLPrimitiveTopologyClassPoint);
    id<MTLRenderPipelineState> expand = pipeline(registers, pass, vertex, fragment, KIND_EXPAND, MTLPrimitiveTopologyClassTriangle);
    if (!capture || !expand || draw->indirect) return false;
    u8 *data;
    u32 parameters[4] = {draw->count, !draw->indexed, 0, 0};
    Span caught = upload_room((u64)vertex->rectangles.vertex_stride * draw->count * draw->instances, &data), numbers = upload(parameters, sizeof parameters);
    [encoder setRenderPipelineState:capture];
    [encoder setVertexBuffer:caught.buffer offset:caught.offset atIndex:vertex->rectangles.capture_buffer];
    [encoder setVertexBuffer:numbers.buffer offset:numbers.offset atIndex:vertex->rectangles.params_buffer];
    [encoder drawPrimitives:MTLPrimitiveTypePoint vertexStart:0 vertexCount:draw->count instanceCount:draw->instances];
    [encoder memoryBarrierWithScope:MTLBarrierScopeBuffers afterStages:MTLRenderStageVertex beforeStages:MTLRenderStageVertex];
    [encoder setRenderPipelineState:expand];
    [encoder setVertexBuffer:caught.buffer offset:caught.offset atIndex:0];
    [encoder setVertexBuffer:zeros offset:0 atIndex:1];
    [encoder setVertexBuffer:numbers.buffer offset:numbers.offset atIndex:2];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:draw->count / 3 * 6 instanceCount:draw->instances];
    return true;
}

void stage_trace(Stage &stage, const char *what, u32 count) {
    if (watched_frame != frame_number || !stage.shader) return;
    say("%s %u: shader %llu hash %#llx, workgroup %u %u %u", what, count, stage.shader->number, stage.shader->info.pgm_hash, stage.shader->info.workgroup_size[0], stage.shader->info.workgroup_size[1], stage.shader->info.workgroup_size[2]);
    for (size_t k = 0; k < stage.shader->buffers.size(); ++k) {
        u32 words[4];
        gcn_buffer_desc about;
        if (stage.shader->buffers[k].type != GCN_BUFFER_GUEST || !gcn_shader_fetch_buffer_sharp(stage.shader->shader, (u32)k, stage.flat.data(), stage.code, words)) continue;
        gcn_decode_buffer(words, &about);
        say("    buffer %zu %#llx+%#x stride %u read %d written %d", k, about.base_address, about.size_bytes, about.stride, stage.shader->buffers[k].is_read, stage.shader->buffers[k].is_written);
    }
    for (size_t k = 0; k < stage.shader->images.size(); ++k) {
        u32 words[8];
        gcn_image_desc about;
        if (!gcn_shader_fetch_image_sharp(stage.shader->shader, (u32)k, stage.flat.data(), words)) continue;
        gcn_decode_image(words, &about);
        say("    image %zu %#llx %ux%ux%u pitch %u levels %u-%u of %u format %u/%u type %u tile %u select %u%u%u%u storage %d", k, about.base_address, about.width, about.height, about.depth, about.pitch, about.base_level, about.last_level, about.num_levels, about.data_format, about.num_format, about.type, about.tiling_index, about.dst_sel[0], about.dst_sel[1], about.dst_sel[2], about.dst_sel[3], stage.shader->images[k].is_storage);
    }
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

}

id<MTLRenderCommandEncoder> render_current(void);

namespace {
id<MTLRenderCommandEncoder> current(void) { return render_current(); }
}

static void start(void) {
    if (zeros) return;
    zeros = [device newBufferWithLength:65536 options:MTLResourceStorageModeShared];
    global_store = [device newBufferWithLength:65536 options:MTLResourceStorageModeShared];
    fault_store = [device newBufferWithLength:GCN_GUEST_FAULT_DWORDS * 4 options:MTLResourceStorageModeShared];
}

void render_draw(const GpuState *state, const Draw *draw) {
    @autoreleasepool {
        start();
        const AmdGpu::Regs &registers = registers_of(state);
        Pass pass;
        if (registers.color_control.mode == AmdGpu::ColorControl::OperationMode::FmaskDecompress || registers.color_control.mode == AmdGpu::ColorControl::OperationMode::Resolve) return void(++skipped[SKIP_MODE]);
        if (!targets_find(state, pass)) return void(++skipped[SKIP_TARGET]);
        if (registers.color_control.mode == AmdGpu::ColorControl::OperationMode::EliminateFastClear) return clears_only(pass);
        if (registers.stage_enable.gs_en || registers.stage_enable.hs_en) return clears_only(pass), void(++skipped[SKIP_STAGES]);
        if (!draw->indirect && !draw->count) return clears_only(pass), void(++skipped[SKIP_EMPTY]);
        Stage stages[2] = {};
        bool pixels = registers.ps_program.Address<u64>() != 0;
        if (!shader_prepare(state, GCN_HW_VS, &stages[0]) || (pixels && !shader_prepare(state, GCN_HW_PS, &stages[1]))) return clears_only(pass), void(++skipped[SKIP_SHADER]);
        Bound bounds[2] = {};
        for (u32 k = 0; k < 2; ++k)
            if (stages[k].shader) textures_prepare(stages[k], bounds[k]);
        PrimitiveType type = registers.primitive_type;
        bool rectangle = type == PrimitiveType::RectList, converted = type == PrimitiveType::QuadList || type == PrimitiveType::TriangleFan || type == PrimitiveType::Polygon;
        MTLPrimitiveType shape = primitive(type);
        id<MTLRenderPipelineState> plain = rectangle ? nil : pipeline(registers, pass, stages[0].shader, stages[1].shader, KIND_PLAIN, shape == MTLPrimitiveTypePoint ? MTLPrimitiveTopologyClassPoint : MTLPrimitiveTopologyClassUnspecified);
        if (!rectangle && !plain) return clears_only(pass), void(++skipped[SKIP_PIPELINE]);
        u32 count = draw->count;
        Span indices = {};
        if (converted && !draw->indirect) indices = index_convert(type, draw, &count);
        else if (draw->indexed) indices = guest_span(draw->indices + (draw->indirect ? 0 : (u64)draw->first * (draw->index_type ? 4 : 2)));
        if (draw->indexed && !indices.buffer) return clears_only(pass), void(++skipped[SKIP_EMPTY]);
        Span arguments = {};
        u32 draws = draw->draws;
        if (draw->indirect) {
            if (draw->counter) {
                guest_wait(draw->counter, 4);
                draws = MIN(draws, *(const u32 *)draw->counter);
            }
            arguments = guest_span(draw->arguments);
            if (!arguments.buffer || !draws || converted || rectangle) return clears_only(pass), void(++skipped[SKIP_KIND]);
        }
        if (!pass_continues(pass, bounds)) pass_begin(pass);
        state_set(registers, pass);
        for (u32 k = 0; k < 2; ++k)
            if (stages[k].shader) stage_bind(state, stages[k], bounds[k], k);
        if (rectangle) {
            if (!rectangles(state, pass, stages, draw)) return void(++skipped[SKIP_KIND]);
        } else {
            [encoder setRenderPipelineState:plain];
            MTLIndexType width = converted || draw->index_type ? MTLIndexTypeUInt32 : MTLIndexTypeUInt16;
            if (draw->indirect) {
                u32 stride = draw->stride ? draw->stride : draw->indexed ? 20 : 16;
                for (u32 k = 0; k < draws; ++k) {
                    if (draw->indexed) [encoder drawIndexedPrimitives:shape indexType:width indexBuffer:indices.buffer indexBufferOffset:indices.offset indirectBuffer:arguments.buffer indirectBufferOffset:arguments.offset + (u64)k * stride];
                    else [encoder drawPrimitives:shape indirectBuffer:arguments.buffer indirectBufferOffset:arguments.offset + (u64)k * stride];
                }
            } else if (indices.buffer) {
                [encoder drawIndexedPrimitives:shape indexCount:count indexType:width indexBuffer:indices.buffer indexBufferOffset:indices.offset instanceCount:draw->instances];
            } else {
                [encoder drawPrimitives:shape vertexStart:0 vertexCount:count instanceCount:draw->instances];
            }
        }
        for (const Bound &bound : bounds)
            for (Image *image : bound.sampled) hazards.image(image->marks, Use::Sample);
        for (const Target &color : pass.colors)
            if (color.image) hazards.image(color.image->marks, Use::Draw);
        if (pass.depth.image) hazards.image(pass.depth.image->marks, pass.depth_write ? Use::Draw : Use::Sample);
        hazards.take(false);
        ++drawn;
        stage_trace(stages[0], "vertex", count);
        stage_trace(stages[1], "pixel", count);
        for (const Target &color : pass.colors)
            if (color.image) image_touch(color.image);
        if (pass.depth.image && (pass.depth_write || pass.depth.clear || registers.depth_control.stencil_enable)) image_touch(pass.depth.image);
        for (const Bound &bound : bounds)
            for (Image *image : bound.written) image_touch(image);
    }
}

void render_dispatch(const GpuState *state, const u32 *groups, u64 arguments) {
    @autoreleasepool {
        start();
        if (groups && (!groups[0] || !groups[1] || !groups[2])) return;
        Stage stage = {};
        if (!shader_prepare(state, GCN_HW_CS, &stage)) return void(++skipped[SKIP_SHADER]);
        shader_running = stage.shader->number;
        bool copies = gpu_shader_copies(stage.shader->info.pgm_hash);
        if (copies && buffer_copy(stage)) return;
        Bound bound = {};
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
        stage_trace(stage, "dispatch", groups ? groups[0] * groups[1] * groups[2] : 0);
        id<MTLComputeCommandEncoder> to = compute_encoder();
        [to setComputePipelineState:stage.shader->compute];
        buffers_bind(state, stage, to, true, [&](id<MTLBuffer> buffer, u64 offset, u32 slot) { [to setBuffer:buffer offset:offset atIndex:slot]; });
        for (u32 k = 0; k < stage.shader->info.msl_num_textures && k < 128; ++k)
            if (bound.textures[k]) [to setTexture:bound.textures[k] atIndex:k];
        for (size_t k = 0; k < stage.shader->samplers.size(); ++k)
            if (stage.shader->samplers[k].msl_sampler < 16) [to setSamplerState:sampler_at(stage, k) atIndex:stage.shader->samplers[k].msl_sampler];
        for (Image *image : bound.sampled) hazards.image(image->marks, Use::Sample);
        for (Image *image : bound.written) hazards.image(image->marks, Use::Store);
        if (!groups) hazards.range(arguments, 12, false);
        static const bool always = option(SET_ALWAYS_WAIT);
        if (hazards.take(false) || always) [to memoryBarrierWithScope:MTLBarrierScopeBuffers | MTLBarrierScopeTextures];
        const u32 *size = stage.shader->info.workgroup_size;
        MTLSize local = MTLSizeMake(size[0], size[1], size[2]);
        if (groups) {
            bool threads = groups[3] >> 5 & 1;
            MTLSize count = threads ? MTLSizeMake((groups[0] + size[0] - 1) / size[0], (groups[1] + size[1] - 1) / size[1], (groups[2] + size[2] - 1) / size[2]) : MTLSizeMake(groups[0], groups[1], groups[2]);
            [to dispatchThreadgroups:count threadsPerThreadgroup:local];
        } else {
            Span span = guest_span(arguments);
            if (!span.buffer) return void(++skipped[SKIP_KIND]);
            [to dispatchThreadgroupsWithIndirectBuffer:span.buffer indirectBufferOffset:span.offset threadsPerThreadgroup:local];
        }
        ++dispatched;
        shader_running = 0;
        for (Image *image : bound.written) image_touch(image);
        if (watched_frame == frame_number) outputs_save(stage.shader->info.pgm_hash, bound);
    }
}

void render_present(const Screen *screen) {
    @autoreleasepool {
        static u64 every = option(SET_SHOT_EVERY);
        static u64 second = option(SET_WATCH_SECOND), began = host_now();
        ++frame_number;
        static u64 dispatches_before;
        static bool scene = option(SET_WATCH_SCENE);
        if (second && !watched_frame && host_now() - began > second * 1000000000ull) watched_frame = frame_number;
        if (scene && !watched_frame && dispatched - dispatches_before > 300 && frame_number > scene_since + 40) watched_frame = frame_number;
        if (dispatched - dispatches_before <= 300) scene_since = frame_number;
        dispatches_before = dispatched;
        render_submit();
        if (watched_frame != frame_number - 1 && (!every || frame_number % every)) return;
        Image *image = image_screen(screen);
        if (!image) return say("frame %llu: no picture at %#llx", frame_number, screen->address);
        static const char *chosen = option_text(SET_SHOT_FOLDER);
        std::string folder = chosen ? chosen : std::string(host_user_folder()) + "/shots";
        mkdir(folder.c_str(), 0755);
        char name[64];
        snprintf(name, sizeof name, "/%06llu.png", frame_number);
        image_save(image->texture, !(screen->format & 0x2200), (folder + name).c_str());
        say("frame %llu saved: %llu draws, %llu dispatches; skipped: shader %llu, target %llu, pipeline %llu, stages %llu, kind %llu, empty %llu, mode %llu", frame_number, drawn, dispatched, skipped[0], skipped[1],
            skipped[2], skipped[3], skipped[4], skipped[5], skipped[6]);
        say("waits: %llu of %llu calls had to wait", hazards.placed, hazards.asked);
        images_print();
        render_print();
    }
}
