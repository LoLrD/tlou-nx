#include "stretch.h"

#include "../stretch/generated/switch.h"
#include "../stretch/stretch.h"
#include "../../menu/panel.h"
#include "draw.h"

namespace {

constexpr u32 SIZES = 5;

const DkShader *screen, *easu, *rcas, *mako;
DkImage between;
DkResHandle between_handle;
u32 linear;

void sampler_make(void) {
    DkSampler about;
    dkSamplerDefaults(&about);
    about.minFilter = about.magFilter = DkFilter_Linear;
    about.wrapMode[0] = about.wrapMode[1] = about.wrapMode[2] = DkWrapMode_ClampToEdge;
    linear = descriptor_sampler(about);
}

DkImageView between_view(u64) {
    DkImageView view;
    dkImageViewDefaults(&view, &between);
    return view;
}

void between_make(void) {
    DkImageLayoutMaker about;
    dkImageLayoutMakerDefaults(&about, device);
    about.flags = DkImageFlags_UsageRender;
    about.format = DkImageFormat_RGB10A2_Unorm;
    about.dimensions[0] = SCREEN_WIDTH;
    about.dimensions[1] = SCREEN_HEIGHT;
    DkImageLayout layout;
    dkImageLayoutInitialize(&layout, &about);
    u32 align = dkImageLayoutGetAlignment(&layout), size = ((u32)dkImageLayoutGetSize(&layout) + align - 1) / align * align;
    Room room = room_take(size, align);
    dkImageInitialize(&between, &layout, room_block(room), room.offset);
    between_handle = dkMakeTextureHandle(descriptor_image(between_view(0), false), linear);
}

void draw(DkResHandle from, StretchTarget to, const DkShader *shader, const StretchSizes &sizes) {
    DkGpuAddr values = upload(&sizes, sizeof sizes).gpu;
    put([=](DkCmdBuf list) {
        DkImageView view_to = to.view(to.detail);
        const DkImageView *target = &view_to;
        DkViewport view = {0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, 0, 1};
        DkViewportSwizzle axes = {DkSwizzle_PositiveX, DkSwizzle_PositiveY, DkSwizzle_PositiveZ, DkSwizzle_PositiveW};
        DkScissor area = {0, 0, SCREEN_WIDTH, SCREEN_HEIGHT};
        DkRasterizerState raster;
        DkColorState color;
        DkColorWriteState writes;
        DkDepthStencilState depth;
        dkRasterizerStateDefaults(&raster);
        dkColorStateDefaults(&color);
        dkColorWriteStateDefaults(&writes);
        dkDepthStencilStateDefaults(&depth);
        raster.cullMode = DkFace_None;
        depth.depthTestEnable = depth.depthWriteEnable = depth.stencilTestEnable = 0;
        const DkShader *codes[2] = {screen, shader};
        dkCmdBufBindRenderTargets(list, &target, 1, NULL);
        dkCmdBufSetViewports(list, 0, &view, 1);
        dkCmdBufSetViewportSwizzles(list, 0, &axes, 1);
        dkCmdBufSetScissors(list, 0, &area, 1);
        dkCmdBufBindRasterizerState(list, &raster);
        dkCmdBufSetPrimitiveRestart(list, false, 0);
        dkCmdBufBindColorState(list, &color);
        dkCmdBufBindColorWriteState(list, &writes);
        dkCmdBufBindDepthStencilState(list, &depth);
        dkCmdBufBindShaders(list, DkStageFlag_GraphicsMask, codes, 2);
        dkCmdBufBindUniformBuffer(list, DkStage_Fragment, SIZES, values, 256);
        dkCmdBufBindTextures(list, DkStage_Fragment, 0, &from, 1);
        dkCmdBufDraw(list, DkPrimitive_Triangles, 3, 1, 0, 0);
    }, call_add({.kind = CALL_SCREEN, .width = SCREEN_WIDTH, .height = SCREEN_HEIGHT}));
}

}

void stretch_start(void) {
    if (screen) return;
    screen = code_own(screen_code, sizeof screen_code);
    easu = code_own(easu_code, sizeof easu_code);
    rcas = code_own(rcas_code, sizeof rcas_code);
    mako = code_own(mako_code, sizeof mako_code);
    sampler_make();
    between_make();
}

void stretch(u32 kind, u32 from, u32 width, u32 height, StretchTarget to) {
    DkResHandle picture = dkMakeTextureHandle(from, linear);
    if (kind == STRETCH_MAKO) {
        draw(picture, to, mako, mako_sizes((float)width, (float)height));
    } else {
        bool sharpens = kind == STRETCH_FSR_FULL;
        draw(picture, sharpens ? StretchTarget{between_view, 0} : to, easu, easu_sizes(kind, (float)width, (float)height, SCREEN_WIDTH, SCREEN_HEIGHT));
        if (sharpens) {
            put([](DkCmdBuf list) { dkCmdBufBarrier(list, DkBarrier_Fragments, DkInvalidateFlags_Image); });
            draw(between_handle, to, rcas, rcas_sizes());
        }
    }
    state_known = false;
    pass_forget();
}

static DkImageView image_target(u64 image) {
    DkImageView view;
    dkImageViewDefaults(&view, (const DkImage *)image);
    view.type = DkImageType_2D;
    view.layerCount = view.mipLevelCount = 1;
    return view;
}

bool stretch_images(Image *from, Image *to) {
    if (to->surface.width != SCREEN_WIDTH || to->surface.height != SCREEN_HEIGHT) return false;
    stretch_start();
    u32 whole = image_whole(from);
    barrier_wanted();
    barrier_place();
    hazards.image(to->marks, Use::Draw);
    stretch((u32)option(SET_UPSCALER), whole, from->surface.width, from->surface.height, {image_target, (u64)to->image});
    return true;
}
