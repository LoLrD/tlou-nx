#include "stretch.h"

#include "../stretch/generated/switch.h"
#include "../stretch/stretch.h"
#include "../../menu/panel.h"
#include "draw.h"

namespace {

struct Between {
    DkImage image;
    DkResHandle handle;
};

const DkShader *easu, *rcas, *mako, *power;
Between blurred, plain;

void between_make(Between &between) {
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
    dkImageInitialize(&between.image, &layout, room_block(room), room.offset);
    DkImageView view;
    dkImageViewDefaults(&view, &between.image);
    between.handle = dkMakeTextureHandle(descriptor_image(view, false), paint_sampler());
}

void draw(PaintName name, DkResHandle from, PaintTarget to, const DkShader *shader, const StretchSizes &sizes) {
    paint({.name = name, .shader = shader, .sizes = sizes, .width = SCREEN_WIDTH, .height = SCREEN_HEIGHT, .pictures = 1, .from = {from}, .to = {to}});
}

}

void stretch_start(void) {
    if (easu) return;
    paint_start();
    easu = code_own(easu_code, sizeof easu_code);
    rcas = code_own(rcas_code, sizeof rcas_code);
    mako = code_own(mako_code, sizeof mako_code);
    power = code_own(gamma_code, sizeof gamma_code);
    between_make(blurred);
}

void stretch(u32 kind, u32 from, u32 width, u32 height, PaintTarget to) {
    DkResHandle picture = dkMakeTextureHandle(from, paint_sampler());
    if (kind == STRETCH_MAKO) {
        draw(PAINT_MAKO, picture, to, mako, mako_sizes((float)width, (float)height));
    } else {
        bool sharpens = kind == STRETCH_FSR_FULL;
        draw(PAINT_EASU, picture, sharpens ? paint_image(&blurred.image) : to, easu, easu_sizes(kind, (float)width, (float)height, SCREEN_WIDTH, SCREEN_HEIGHT));
        if (sharpens) {
            paint_wait();
            draw(PAINT_RCAS, blurred.handle, to, rcas, rcas_sizes());
        }
    }
    paint_end();
}

void gamma_start(void) {
    if (!plain.handle) between_make(plain);
}

void gamma_paint(float gamma, u32 from, float wide, float high, PaintTarget to) {
    draw(PAINT_GAMMA, dkMakeTextureHandle(from, paint_sampler()), to, power, gamma_sizes(gamma, wide, high));
    paint_end();
}

void gamma_stretch(float gamma, u32 kind, u32 from, u32 width, u32 height, PaintTarget to) {
    stretch(kind, from, width, height, paint_image(&plain.image));
    paint_wait();
    draw(PAINT_GAMMA, plain.handle, to, power, gamma_sizes(gamma, 1, 1));
    paint_end();
}

bool stretch_images(Image *from, Image *to) {
    if (to->surface.width != SCREEN_WIDTH || to->surface.height != SCREEN_HEIGHT) return false;
    stretch_start();
    u32 whole = image_whole(from);
    barrier_wanted();
    barrier_place();
    hazards.image(to->marks, Use::Draw);
    stretch((u32)option(SET_UPSCALER), whole, from->surface.width, from->surface.height, paint_image(to->image));
    return true;
}
