#include "metal.h"

#include "../stretch/generated/mac.h"
#include "../stretch/stretch.h"
#include "../../menu/panel.h"

namespace {

constexpr NSUInteger SIZES = 5;
constexpr MTLPixelFormat FORMAT = MTLPixelFormatRGB10A2Unorm;

id<MTLRenderPipelineState> pipeline(const char *text, MTLPixelFormat format, const char *what) {
    static id<MTLFunction> screen = function_of(screen_text, MTLFunctionTypeVertex, "the vertices of the stretch");
    static NSMutableDictionary<NSString *, id<MTLRenderPipelineState>> *made = [NSMutableDictionary new];
    NSString *name = [NSString stringWithFormat:@"%s %lu", what, (unsigned long)format];
    if (made[name]) return made[name];
    MTLRenderPipelineDescriptor *about = [MTLRenderPipelineDescriptor new];
    about.vertexFunction = screen;
    about.fragmentFunction = function_of(text, MTLFunctionTypeFragment, what);
    about.colorAttachments[0].pixelFormat = format;
    NSError *error = nil;
    made[name] = [device newRenderPipelineStateWithDescriptor:about error:&error];
    if (!made[name]) stop("Metal refused %s: %s", what, error.localizedDescription.UTF8String);
    return made[name];
}

id<MTLTexture> target_make(void) {
    MTLTextureDescriptor *about = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:FORMAT width:SCREEN_WIDTH height:SCREEN_HEIGHT mipmapped:NO];
    about.usage = MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget;
    about.storageMode = MTLStorageModePrivate;
    return [device newTextureWithDescriptor:about];
}

id<MTLSamplerState> sampler_make(void) {
    MTLSamplerDescriptor *about = [MTLSamplerDescriptor new];
    about.minFilter = about.magFilter = MTLSamplerMinMagFilterLinear;
    return [device newSamplerStateWithDescriptor:about];
}

id<MTLTexture> draw(id<MTLTexture> from, id<MTLTexture> to, const char *text, const char *what, const StretchSizes &sizes) {
    static id<MTLSamplerState> linear = sampler_make();
    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor new];
    pass.colorAttachments[0].texture = to;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderPipelineState> shader = pipeline(text, to.pixelFormat, what);
    id<MTLRenderCommandEncoder> list = render_encoder(pass);
    [list setRenderPipelineState:shader];
    [list setFragmentBytes:&sizes length:sizeof sizes atIndex:SIZES];
    [list setFragmentTexture:from atIndex:0];
    [list setFragmentSamplerState:linear atIndex:0];
    [list drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    return to;
}

id<MTLTexture> stretch(u32 kind, id<MTLTexture> from, id<MTLTexture> to) {
    static id<MTLTexture> between = target_make();
    float width = (float)from.width, height = (float)from.height;
    if (kind == STRETCH_MAKO) return draw(from, to, mako_text, "MAKO", mako_sizes(width, height));
    StretchSizes sizes = easu_sizes(kind, width, height, SCREEN_WIDTH, SCREEN_HEIGHT);
    if (kind != STRETCH_FSR_FULL) return draw(from, to, easu_text, "FSR", sizes);
    return draw(draw(from, between, easu_text, "FSR", sizes), to, rcas_text, "the sharpening of FSR", rcas_sizes());
}

}

id<MTLTexture> stretched(Image *from) {
    static u32 kind = (u32)option(SET_UPSCALER);
    static id<MTLTexture> whole = target_make();
    return kind && from->surface.height < SCREEN_HEIGHT ? stretch(kind, target_view({from, 0}, from->format, 0), whole) : from->texture;
}

bool stretch_images(Image *from, Image *to) {
    if (to->texture.width != SCREEN_WIDTH || to->texture.height != SCREEN_HEIGHT) return false;
    stretch((u32)option(SET_UPSCALER), target_view({from, 0}, from->format, 0), target_view({to, 0}, to->format, 0));
    return true;
}
