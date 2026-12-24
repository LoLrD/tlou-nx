#include "metal.h"

#include <map>
#include <string.h>
#include <unordered_map>

#import <CoreGraphics/CoreGraphics.h>
#import <ImageIO/ImageIO.h>

namespace {

using AmdGpu::DataFormat;
using AmdGpu::NumberFormat;

std::multimap<u64, Image *> images;
std::unordered_map<u64, Meta> metas;
std::unordered_map<u64, id<MTLSamplerState>> samplers;
id<MTLTexture> nothing[3];
u64 loads, stores, made, bytes_total, longest;

u64 fingerprint(u64 at, u64 size) {
    u64 hash = 0xCBF29CE484222325ull, step = size / 64 & ~7ull;
    step = step < 8 ? 8 : step;
    for (u64 k = 0; k + 8 <= size; k += step) hash = (hash ^ *(const u64 *)(at + k)) * 0x100000001B3ull;
    return hash;
}

bool compressed(MTLPixelFormat format) { return format >= MTLPixelFormatBC1_RGBA && format <= MTLPixelFormatBC7_RGBAUnorm_sRGB; }

void retire(Image *image) {
    auto range = images.equal_range(image->address);
    for (auto at = range.first; at != range.second; ++at)
        if (at->second == image) {
            images.erase(at);
            break;
        }
    bytes_total -= image->bytes;
    delete image;
}

void load(Image *image) {
    guest_wait(image->address, image->bytes);
    const Surface &surface = image->surface;
    const u8 *from = (const u8 *)image->address;
    for (u32 k = 0; k < surface.levels; ++k) {
        const Level &level = image->levels[k];
        u64 row = (u64)level.columns * surface.bits / 8, slice = row * level.rows;
        u8 *data;
        Span span = upload_room(slice * level.slices, &data);
        for (u32 s = 0; s < level.slices; ++s) surface_read(&surface, &level, from, s, data + slice * s, row);
        u32 width = surface.width >> k ? surface.width >> k : 1, height = surface.height >> k ? surface.height >> k : 1;
        MTLBlitOption how = image->format == MTLPixelFormatDepth32Float_Stencil8 ? MTLBlitOptionDepthFromDepthStencil : MTLBlitOptionNone;
        for (u32 s = 0; s < (surface.volume ? 1 : level.slices); ++s)
            [blit_encoder() copyFromBuffer:span.buffer sourceOffset:span.offset + slice * s sourceBytesPerRow:row sourceBytesPerImage:slice sourceSize:MTLSizeMake(width, height, surface.volume ? level.slices : 1)
                                 toTexture:image->texture destinationSlice:s destinationLevel:k destinationOrigin:MTLOriginMake(0, 0, 0) options:how];
    }
    image->print = fingerprint(image->address, image->bytes);
    image->order = ++work_order;
    image->checked = frame_number;
    image->on_gpu = false;
    ++loads;
}

void store(Image *image) {
    if (image->stored == image->order || (image->is_depth && image->surface.bits == 16 && image->format != MTLPixelFormatDepth16Unorm)) return;
    const Surface &surface = image->surface;
    std::vector<Span> spans;
    for (u32 k = 0; k < surface.levels; ++k) {
        const Level &level = image->levels[k];
        u64 row = (u64)level.columns * surface.bits / 8, slice = row * level.rows;
        u8 *data;
        Span span = upload_room(slice * level.slices, &data);
        spans.push_back(span);
        u32 width = surface.width >> k ? surface.width >> k : 1, height = surface.height >> k ? surface.height >> k : 1;
        MTLBlitOption how = image->format == MTLPixelFormatDepth32Float_Stencil8 ? MTLBlitOptionDepthFromDepthStencil : MTLBlitOptionNone;
        for (u32 s = 0; s < (surface.volume ? 1 : level.slices); ++s)
            [blit_encoder() copyFromTexture:image->texture sourceSlice:s sourceLevel:k sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(width, height, surface.volume ? level.slices : 1)
                                   toBuffer:span.buffer destinationOffset:span.offset + slice * s destinationBytesPerRow:row destinationBytesPerImage:slice options:how];
    }
    render_drain();
    for (u32 k = 0; k < surface.levels; ++k) {
        const Level &level = image->levels[k];
        u64 row = (u64)level.columns * surface.bits / 8, slice = row * level.rows;
        const u8 *data = (const u8 *)spans[k].buffer.contents + spans[k].offset;
        for (u32 s = 0; s < level.slices; ++s) surface_write(&surface, &level, (u8 *)image->address, s, data + slice * s, row);
    }
    image->print = fingerprint(image->address, image->bytes);
    image->stored = image->order;
    ++stores;
}

void refresh(Image *image) {
    if (guest_write_order(image->address, image->bytes) > image->order) return load(image);
    if (image->checked == frame_number) return;
    image->checked = frame_number;
    if (fingerprint(image->address, image->bytes) != image->print) load(image);
}

id<MTLTexture> create(const Surface &surface, MTLPixelFormat format, bool depth) {
    MTLTextureDescriptor *about = [MTLTextureDescriptor new];
    about.textureType = surface.volume ? MTLTextureType3D : MTLTextureType2DArray;
    about.pixelFormat = format;
    about.width = surface.width;
    about.height = surface.height;
    about.depth = surface.volume ? surface.depth : 1;
    about.arrayLength = surface.volume ? 1 : surface.layers;
    about.mipmapLevelCount = surface.levels;
    about.storageMode = MTLStorageModePrivate;
    about.hazardTrackingMode = MTLHazardTrackingModeUntracked;
    about.usage = MTLTextureUsageShaderRead | MTLTextureUsagePixelFormatView;
    if (!compressed(format)) about.usage |= MTLTextureUsageRenderTarget;
    if (!compressed(format) && !depth && format != MTLPixelFormatRGB9E5Float) about.usage |= MTLTextureUsageShaderWrite;
    id<MTLTexture> texture = [device newTextureWithDescriptor:about];
    if (!texture) stop("Metal refused a texture %ux%ux%u, %u layers, %u levels, format %lu", surface.width, surface.height, surface.depth, surface.layers, surface.levels, (unsigned long)format);
    return texture;
}

u32 rounded(u32 value) { return (value + 7) & ~7u; }

bool fits(const Image *image, const Surface &wanted, bool depth) {
    const Surface &have = image->surface;
    return have.bits == wanted.bits && have.block == wanted.block && have.volume == wanted.volume && have.pitch == wanted.pitch && rounded(have.height) == rounded(wanted.height) &&
           have.levels >= wanted.levels && have.layers >= wanted.layers && have.depth >= wanted.depth && have.tile_mode == wanted.tile_mode && (!depth || image->is_depth);
}

void resize(Image *image, const Surface &wanted) {
    Surface surface = image->surface;
    surface.width = wanted.width;
    surface.height = wanted.height;
    id<MTLTexture> texture = create(surface, image->format, image->is_depth);
    id<MTLTexture> from = image->texture;
    for (u32 k = 0; k < surface.levels; ++k)
        for (u32 s = 0; s < surface.layers; ++s) {
            u32 width = MIN(from.width >> k, texture.width >> k), height = MIN(from.height >> k, texture.height >> k);
            [blit_encoder() copyFromTexture:from sourceSlice:s sourceLevel:k sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(width ? width : 1, height ? height : 1, 1)
                                  toTexture:texture destinationSlice:s destinationLevel:k destinationOrigin:MTLOriginMake(0, 0, 0)];
        }
    image->texture = texture;
    image->surface = surface;
    image->bytes = surface_layout(&surface, image->levels);
    image->views.clear();
    image->print = fingerprint(image->address, image->bytes);
}

Image *find(u64 address, const Surface &wanted, MTLPixelFormat format, bool depth, bool exact) {
    auto range = images.equal_range(address);
    for (auto at = range.first; at != range.second; ++at) {
        Image *image = at->second;
        if (!fits(image, wanted, depth)) continue;
        if (exact && (image->surface.width != wanted.width || image->surface.height != wanted.height) && !image->surface.volume) resize(image, wanted);
        return image;
    }
    Level levels[MAX_LEVELS];
    u64 bytes = surface_layout(&wanted, levels);
    if (!bytes || !guest_present(address, bytes)) return nullptr;
    std::vector<Image *> old;
    for (auto at = images.lower_bound(address > longest ? address - longest : 0); at != images.end() && at->first < address + bytes; ++at)
        if (at->first + at->second->bytes > address) old.push_back(at->second);
    for (Image *image : old) {
        if (image->on_gpu) store(image);
        if (image->address == address || image->on_gpu) retire(image);
    }
    Image *image = new Image();
    image->address = address;
    image->bytes = bytes;
    image->surface = wanted;
    memcpy(image->levels, levels, sizeof levels);
    image->format = format;
    image->is_depth = depth;
    image->fresh = true;
    image->texture = create(wanted, format, depth);
    images.emplace(address, image);
    longest = MAX(longest, bytes);
    bytes_total += bytes;
    ++made;
    load(image);
    return image;
}

MTLTextureSwizzle channel(u32 select) {
    switch (select) {
    case 0: return MTLTextureSwizzleZero;
    case 1: return MTLTextureSwizzleOne;
    case 5: return MTLTextureSwizzleGreen;
    case 6: return MTLTextureSwizzleBlue;
    case 7: return MTLTextureSwizzleAlpha;
    default: return MTLTextureSwizzleRed;
    }
}

id<MTLTexture> view(Image *image, View wanted) {
    for (const View &have : image->views)
        if (have.format == wanted.format && have.type == wanted.type && have.level == wanted.level && have.levels == wanted.levels && have.layer == wanted.layer && have.layers == wanted.layers &&
            have.swizzle == wanted.swizzle)
            return have.texture;
    MTLTextureSwizzleChannels swizzle = MTLTextureSwizzleChannelsMake(channel(wanted.swizzle & 7), channel(wanted.swizzle >> 4 & 7), channel(wanted.swizzle >> 8 & 7), channel(wanted.swizzle >> 12 & 7));
    NSRange levels = NSMakeRange(wanted.level, wanted.levels), layers = NSMakeRange(wanted.layer, wanted.layers);
    wanted.texture = wanted.swizzle == 0x7654 ? [image->texture newTextureViewWithPixelFormat:wanted.format textureType:wanted.type levels:levels slices:layers]
                                              : [image->texture newTextureViewWithPixelFormat:wanted.format textureType:wanted.type levels:levels slices:layers swizzle:swizzle];
    if (wanted.texture) image->views.push_back(wanted);
    return wanted.texture;
}

}

MTLPixelFormat color_format(DataFormat data, NumberFormat number) {
    bool srgb = number == NumberFormat::Srgb, snorm = number == NumberFormat::Snorm, real = number == NumberFormat::Float, whole = number == NumberFormat::Uint, negative = number == NumberFormat::Sint;
    switch (data) {
    case DataFormat::Format8: return whole ? MTLPixelFormatR8Uint : negative ? MTLPixelFormatR8Sint : snorm ? MTLPixelFormatR8Snorm : srgb ? MTLPixelFormatR8Unorm_sRGB : MTLPixelFormatR8Unorm;
    case DataFormat::Format16: return real ? MTLPixelFormatR16Float : whole ? MTLPixelFormatR16Uint : negative ? MTLPixelFormatR16Sint : snorm ? MTLPixelFormatR16Snorm : MTLPixelFormatR16Unorm;
    case DataFormat::Format8_8: return whole ? MTLPixelFormatRG8Uint : negative ? MTLPixelFormatRG8Sint : snorm ? MTLPixelFormatRG8Snorm : srgb ? MTLPixelFormatRG8Unorm_sRGB : MTLPixelFormatRG8Unorm;
    case DataFormat::Format32: return whole ? MTLPixelFormatR32Uint : negative ? MTLPixelFormatR32Sint : MTLPixelFormatR32Float;
    case DataFormat::Format16_16: return real ? MTLPixelFormatRG16Float : whole ? MTLPixelFormatRG16Uint : negative ? MTLPixelFormatRG16Sint : snorm ? MTLPixelFormatRG16Snorm : MTLPixelFormatRG16Unorm;
    case DataFormat::Format10_11_11: case DataFormat::Format11_11_10: return MTLPixelFormatRG11B10Float;
    case DataFormat::Format2_10_10_10: case DataFormat::Format10_10_10_2: return whole ? MTLPixelFormatRGB10A2Uint : MTLPixelFormatRGB10A2Unorm;
    case DataFormat::Format8_8_8_8:
        return whole ? MTLPixelFormatRGBA8Uint : negative ? MTLPixelFormatRGBA8Sint : snorm ? MTLPixelFormatRGBA8Snorm : srgb ? MTLPixelFormatRGBA8Unorm_sRGB : MTLPixelFormatRGBA8Unorm;
    case DataFormat::Format32_32: return whole ? MTLPixelFormatRG32Uint : negative ? MTLPixelFormatRG32Sint : MTLPixelFormatRG32Float;
    case DataFormat::Format16_16_16_16:
        return real ? MTLPixelFormatRGBA16Float : whole ? MTLPixelFormatRGBA16Uint : negative ? MTLPixelFormatRGBA16Sint : snorm ? MTLPixelFormatRGBA16Snorm : MTLPixelFormatRGBA16Unorm;
    case DataFormat::Format32_32_32_32: return whole ? MTLPixelFormatRGBA32Uint : negative ? MTLPixelFormatRGBA32Sint : MTLPixelFormatRGBA32Float;
    case DataFormat::Format5_6_5: return MTLPixelFormatB5G6R5Unorm;
    case DataFormat::Format1_5_5_5: case DataFormat::Format5_5_5_1: return MTLPixelFormatBGR5A1Unorm;
    case DataFormat::Format4_4_4_4: return MTLPixelFormatABGR4Unorm;
    case DataFormat::Format5_9_9_9: return MTLPixelFormatRGB9E5Float;
    case DataFormat::FormatBc1: return srgb ? MTLPixelFormatBC1_RGBA_sRGB : MTLPixelFormatBC1_RGBA;
    case DataFormat::FormatBc2: return srgb ? MTLPixelFormatBC2_RGBA_sRGB : MTLPixelFormatBC2_RGBA;
    case DataFormat::FormatBc3: return srgb ? MTLPixelFormatBC3_RGBA_sRGB : MTLPixelFormatBC3_RGBA;
    case DataFormat::FormatBc4: return snorm ? MTLPixelFormatBC4_RSnorm : MTLPixelFormatBC4_RUnorm;
    case DataFormat::FormatBc5: return snorm ? MTLPixelFormatBC5_RGSnorm : MTLPixelFormatBC5_RGUnorm;
    case DataFormat::FormatBc6: return snorm ? MTLPixelFormatBC6H_RGBFloat : MTLPixelFormatBC6H_RGBUfloat;
    case DataFormat::FormatBc7: return srgb ? MTLPixelFormatBC7_RGBAUnorm_sRGB : MTLPixelFormatBC7_RGBAUnorm;
    default: return MTLPixelFormatInvalid;
    }
}

void images_start(void) {
    Surface one = {.width = 1, .height = 1, .depth = 1, .pitch = 1, .levels = 1, .layers = 1, .bits = 32};
    MTLTextureType types[3] = {MTLTextureType2D, MTLTextureType2DArray, MTLTextureType3D};
    for (u32 k = 0; k < 3; ++k) {
        MTLTextureDescriptor *about = [MTLTextureDescriptor new];
        about.textureType = types[k];
        about.pixelFormat = MTLPixelFormatRGBA8Unorm;
        about.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
        about.width = about.height = one.width;
        nothing[k] = [device newTextureWithDescriptor:about];
        u32 black = 0;
        [nothing[k] replaceRegion:MTLRegionMake3D(0, 0, 0, 1, 1, 1) mipmapLevel:0 slice:0 withBytes:&black bytesPerRow:4 bytesPerImage:4];
    }
}

static MTLTextureType type_of(u32 view_type) { return view_type == 10 ? MTLTextureType3D : view_type == 9 || view_type == 8 ? MTLTextureType2D : MTLTextureType2DArray; }

id<MTLTexture> image_null(const gcn_image_binding &binding) {
    MTLTextureType type = type_of(binding.view_type);
    return nothing[type == MTLTextureType2D ? 0 : type == MTLTextureType2DArray ? 1 : 2];
}

Image *image_of(const u32 *words, bool store) {
    AmdGpu::Image about;
    memcpy(&about, words, 32);
    DataFormat data = about.GetDataFmt();
    MTLPixelFormat format = color_format(data, about.GetNumberFmt());
    if (format == MTLPixelFormatInvalid || about.NumSamples() > 1) return nullptr;
    Surface surface = {};
    surface.width = (u32)about.width + 1;
    surface.height = (u32)about.height + 1;
    surface.volume = about.GetType() == AmdGpu::ImageType::Color3D;
    surface.depth = surface.volume ? (u32)about.depth + 1 : 1;
    surface.pitch = about.Pitch();
    surface.levels = MIN(MAX(about.NumLevels(), 1u), 16u);
    surface.layers = surface.volume ? 1 : MAX(about.NumLayers(), 1u);
    surface.bits = format_bits((u32)data);
    surface.block = format_block((u32)data);
    surface.tile_mode = (u32)about.GetTileMode();
    surface.pow2 = about.pow2pad;
    u64 address = about.Address();
    auto range = images.equal_range(address);
    for (auto at = range.first; at != range.second; ++at) {
        Image *image = at->second;
        if (image->is_depth && image->on_gpu && !store && image->surface.pitch == surface.pitch) return image;
    }
    for (auto &[start, image] : images)
        if (image->is_depth && image->stencil == address && surface.bits == 8) return image;
    Image *image = find(address, surface, format, false, true);
    if (image) refresh(image);
    return image;
}

id<MTLTexture> image_view(Image *image, const u32 *words, const gcn_image_binding &binding, u32 level) {
    AmdGpu::Image about;
    memcpy(&about, words, 32);
    View wanted = {};
    wanted.type = type_of(binding.view_type);
    wanted.format = color_format(about.GetDataFmt(), about.GetNumberFmt());
    wanted.level = MIN(about.base_level + level, image->surface.levels - 1);
    wanted.levels = binding.is_storage || binding.num_bindings > 1 ? 1 : MIN(about.NumViewLevels(binding.is_array), image->surface.levels - wanted.level);
    wanted.layer = image->surface.volume ? 0 : MIN((u32)about.base_array, image->surface.layers - 1);
    wanted.layers = wanted.type == MTLTextureType2DArray ? MIN(about.NumViewLayers(binding.is_array), image->surface.layers - wanted.layer) : 1;
    auto select = about.DstSelect();
    wanted.swizzle = binding.is_storage ? 0x7654 : (u32)select.r | (u32)select.g << 4 | (u32)select.b << 8 | (u32)select.a << 12;
    if (image->is_depth) {
        bool stencil = image->stencil == about.Address() && image->stencil != image->address;
        wanted.format = !stencil ? image->format : MTLPixelFormatX32_Stencil8;
        u32 only = 0;
        for (u32 k = 0; k < 4; ++k) only |= ((wanted.swizzle >> 4 * k & 7) == 1 ? 1 : (wanted.swizzle >> 4 * k & 7) == 0 ? 0 : 4) << 4 * k;
        wanted.swizzle = only;
    }
    if (image->surface.volume && wanted.type != MTLTextureType3D) wanted.type = MTLTextureType3D;
    return view(image, wanted);
}

id<MTLTexture> target_view(Image *image, MTLPixelFormat format, u32 layer) {
    if (image->surface.volume) return image->texture;
    return view(image, {format, MTLTextureType2D, 0, 1, MIN(layer, image->surface.layers - 1), 1, 0x7654, nil});
}

Image *image_color(const AmdGpu::ColorBuffer &target, u32 width, u32 height) {
    DataFormat data = target.GetDataFmt();
    MTLPixelFormat format = color_format(data, target.GetNumberFmt());
    if (format == MTLPixelFormatInvalid) return nullptr;
    Surface surface = {};
    surface.pitch = target.Pitch();
    surface.width = MIN(surface.pitch, width);
    surface.height = target.Height();
    if (rounded(height) == surface.height) surface.height = height;
    surface.depth = surface.levels = 1;
    surface.layers = target.BaseSlice() + 1;
    surface.bits = format_bits((u32)data);
    surface.tile_mode = (u32)target.GetTileMode();
    Image *image = find(target.Address(), surface, format, false, false);
    if (image) refresh(image);
    return image;
}

Image *image_depth(const AmdGpu::Regs &registers, u32 width, u32 height) {
    const AmdGpu::DepthBuffer &depth = registers.depth_buffer;
    if (!depth.DepthValid()) return nullptr;
    bool half = depth.z_info.format == AmdGpu::DepthBuffer::ZFormat::Z16, stencil = depth.StencilValid();
    Surface surface = {};
    surface.pitch = depth.Pitch();
    surface.width = MIN(surface.pitch, width);
    surface.height = depth.Height();
    if (rounded(height) == surface.height) surface.height = height;
    surface.depth = surface.levels = 1;
    surface.layers = registers.depth_view.slice_start + 1;
    surface.bits = half ? 16 : 32;
    surface.tile_mode = depth.z_info.tile_mode_index;
    MTLPixelFormat format = stencil ? MTLPixelFormatDepth32Float_Stencil8 : half ? MTLPixelFormatDepth16Unorm : MTLPixelFormatDepth32Float;
    if (stencil && half) return nullptr;
    Image *image = find(depth.DepthAddress(), surface, format, true, false);
    if (!image) return nullptr;
    if (stencil && image->format != MTLPixelFormatDepth32Float_Stencil8) {
        retire(image);
        image = find(depth.DepthAddress(), surface, format, true, false);
    }
    if (stencil) image->stencil = depth.StencilAddress();
    return image;
}

Image *image_screen(const Screen *screen) {
    auto range = images.equal_range(screen->address);
    for (auto at = range.first; at != range.second; ++at)
        if (at->second->surface.pitch == screen->pitch) return at->second;
    return nullptr;
}

void image_touch(Image *image) {
    image->on_gpu = true;
    image->order = ++work_order;
    image->fresh = false;
}

void images_flush(u64 at, u64 size) {
    for (auto k = images.lower_bound(at > longest ? at - longest : 0); k != images.end() && k->first < at + size; ++k) {
        Image *image = k->second;
        if (image->on_gpu && k->first + image->bytes > at) store(image);
    }
}

void meta_register(u64 at) { metas.try_emplace(at); }
bool meta_clear(u64 at, u64 size, u32 value) {
    bool found = false;
    for (auto &[start, meta] : metas)
        if (start >= at && start < at + size) meta = {value, true}, found = true;
    return found;
}
bool meta_take(u64 at) {
    auto meta = metas.find(at);
    if (meta == metas.end() || !meta->second.cleared) return false;
    meta->second.cleared = false;
    return true;
}

id<MTLSamplerState> sampler_of(const u32 *words, bool compare) {
    u64 key = ((words[0] * 0x9E3779B97F4A7C15ull ^ words[1]) * 0x9E3779B97F4A7C15ull ^ words[2]) * 0x9E3779B97F4A7C15ull ^ words[3] ^ (u64)compare << 63;
    __strong id<MTLSamplerState> &have = samplers[key];
    if (have) return have;
    gcn_sampler_desc about;
    gcn_decode_sampler(words, &about);
    static const MTLSamplerAddressMode modes[8] = {MTLSamplerAddressModeRepeat, MTLSamplerAddressModeMirrorRepeat, MTLSamplerAddressModeClampToEdge, MTLSamplerAddressModeMirrorClampToEdge,
                                                   MTLSamplerAddressModeClampToBorderColor, MTLSamplerAddressModeMirrorClampToEdge, MTLSamplerAddressModeClampToBorderColor, MTLSamplerAddressModeMirrorClampToEdge};
    MTLSamplerDescriptor *made = [MTLSamplerDescriptor new];
    made.sAddressMode = modes[about.clamp_x];
    made.tAddressMode = modes[about.clamp_y];
    made.rAddressMode = modes[about.clamp_z];
    made.magFilter = about.xy_mag_filter & 1 ? MTLSamplerMinMagFilterLinear : MTLSamplerMinMagFilterNearest;
    made.minFilter = about.xy_min_filter & 1 ? MTLSamplerMinMagFilterLinear : MTLSamplerMinMagFilterNearest;
    made.mipFilter = about.mip_filter == 2 ? MTLSamplerMipFilterLinear : about.mip_filter == 1 ? MTLSamplerMipFilterNearest : MTLSamplerMipFilterNotMipmapped;
    made.maxAnisotropy = about.xy_min_filter >= 2 ? 1u << MIN(about.max_aniso, 4) : 1;
    made.lodMinClamp = about.min_lod;
    made.lodMaxClamp = MAX(about.max_lod, about.min_lod);
    made.borderColor = about.border_color_type == 2 ? MTLSamplerBorderColorOpaqueWhite : about.border_color_type == 1 ? MTLSamplerBorderColorOpaqueBlack : MTLSamplerBorderColorTransparentBlack;
    if (compare) made.compareFunction = (MTLCompareFunction)about.depth_compare_func;
    return have = [device newSamplerStateWithDescriptor:made];
}

void image_save(id<MTLTexture> texture, const char *path) {
    u32 width = (u32)texture.width, height = (u32)texture.height;
    bool ten = texture.pixelFormat == MTLPixelFormatRGB10A2Unorm;
    id<MTLBuffer> buffer = [device newBufferWithLength:(u64)width * height * 4 options:MTLResourceStorageModeShared];
    [blit_encoder() copyFromTexture:texture sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(width, height, 1) toBuffer:buffer destinationOffset:0 destinationBytesPerRow:width * 4
           destinationBytesPerImage:(u64)width * height * 4];
    render_drain();
    u32 *pixels = (u32 *)buffer.contents;
    for (u64 k = 0; k < (u64)width * height; ++k) {
        u32 p = pixels[k];
        pixels[k] = (ten ? (p >> 2 & 0xFF) | (p >> 12 & 0xFF) << 8 | (p >> 22 & 0xFF) << 16 : p & 0xFFFFFF) | 0xFF000000u;
    }
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef context = CGBitmapContextCreate(pixels, width, height, 8, width * 4, space, kCGImageAlphaNoneSkipLast);
    CGImageRef picture = CGBitmapContextCreateImage(context);
    NSURL *url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path]];
    CGImageDestinationRef file = CGImageDestinationCreateWithURL((__bridge CFURLRef)url, CFSTR("public.png"), 1, NULL);
    CGImageDestinationAddImage(file, picture, NULL);
    CGImageDestinationFinalize(file);
    CFRelease(file);
    CGImageRelease(picture);
    CGContextRelease(context);
    CGColorSpaceRelease(space);
}

void images_print(void) { say("images: %zu alive of %llu made, %llu MB of game memory, %llu loads, %llu written back", images.size(), made, bytes_total >> 20, loads, stores); }
