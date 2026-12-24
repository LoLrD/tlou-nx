#pragma once

#import <Metal/Metal.h>

#include <vector>

#include "../pm4/render.h"
#include "../pm4/tiling.h"
#include "gcn_recompiler.h"
#include "video_core/amdgpu/regs.h"

extern "C" {
void say(const char *format, ...) __attribute__((format(printf, 1, 2)));
_Noreturn void stop(const char *format, ...) __attribute__((format(printf, 1, 2)));
u64 option(const char *name, u64 otherwise);
}

struct Span {
    id<MTLBuffer> buffer;
    u64 offset, room;
};

struct Image {
    u64 address, bytes, print, checked, loaded;
    Surface surface;
    Level levels[MAX_LEVELS];
    MTLPixelFormat format;
    id<MTLTexture> texture;
    bool on_gpu, is_depth, cleared;
    u64 stencil_address, meta_address, used;
    float clear[4];
};

struct Shader {
    gcn_shader *shader;
    gcn_shader_info info;
    std::vector<gcn_buffer_binding> buffers;
    std::vector<gcn_image_binding> images;
    std::vector<gcn_sampler_binding> samplers;
    id<MTLFunction> function;
    id<MTLComputePipelineState> compute;
    gcn_rectlist_msl rectangles;
    id<MTLFunction> capture, expand;
    u64 number;
};

struct Stage {
    Shader *shader;
    u64 code;
    u32 user[16];
    std::vector<u32> flat;
};

extern id<MTLDevice> device;
extern u64 batch_number, frame_number;

id<MTLRenderCommandEncoder> render_encoder(MTLRenderPassDescriptor *pass);
id<MTLComputeCommandEncoder> compute_encoder(void);
id<MTLBlitCommandEncoder> blit_encoder(void);
void encoder_end(void);

Span guest_span(u64 at);
Span upload_room(u64 size, u8 **data);
Span upload(const void *data, u64 size);
void use_guest_memory(id<MTLCommandEncoder> encoder, bool write);
Span guest_pages(void);
void guest_written(u64 at, u64 size);
u64 guest_write_batch(u64 at, u64 size);
void guest_wait(u64 at, u64 size);
bool guest_read(void *context, u64 at, void *out, u64 size);
bool guest_present(u64 at, u64 size);

const AmdGpu::Regs &registers_of(const GpuState *state);
bool shader_prepare(const GpuState *state, gcn_hw_stage stage, Stage *out);
id<MTLComputePipelineState> compute_pipeline(id<MTLFunction> function, const char *what);
void images_start(void);
id<MTLTexture> image_sampled(const gcn_image_desc &about, const gcn_image_binding &binding, u32 level);
id<MTLSamplerState> sampler_of(const u32 *words, bool compare);
Image *image_color(const AmdGpu::ColorBuffer &target);
Image *image_depth(const AmdGpu::Regs &registers);
Image *image_screen(const Screen *screen);
bool image_meta_clear(u64 at, u64 size, u32 value);
void image_touch(Image *image);
void image_save(id<MTLTexture> texture, const char *path);
MTLPixelFormat color_format(u32 data_format, u32 number_format);
