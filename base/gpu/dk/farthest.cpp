#include "paint.h"

#include "../../runtime/worked.h"
#include "../pm4/farthest.h"
#include "../stretch/generated/switch.h"
#include "draw.h"

namespace {

const DkShader *shader;
DkImage small, straight[Farthest::KEPT];
Block room;
Farthest farthest;

void small_make(void) {
    DkImageLayoutMaker about;
    dkImageLayoutMakerDefaults(&about, device);
    about.flags = DkImageFlags_UsageRender;
    about.format = DkImageFormat_R32_Float;
    about.dimensions[0] = FAR_COLUMNS;
    about.dimensions[1] = FAR_ROWS;
    DkImageLayout layout;
    dkImageLayoutInitialize(&layout, &about);
    Room place = room_take((u32)dkImageLayoutGetSize(&layout), dkImageLayoutGetAlignment(&layout));
    dkImageInitialize(&small, &layout, room_block(place), place.offset);
}

void straight_make(void) {
    DkImageLayoutMaker about;
    dkImageLayoutMakerDefaults(&about, device);
    about.flags = DkImageFlags_PitchLinear | DkImageFlags_UsageRender;
    about.format = DkImageFormat_R32_Float;
    about.dimensions[0] = FAR_COLUMNS;
    about.dimensions[1] = FAR_ROWS;
    about.pitchStride = (u32)Farthest::LINE;
    DkImageLayout layout;
    dkImageLayoutInitialize(&layout, &about);
    for (u32 k = 0; k < Farthest::KEPT; ++k) dkImageInitialize(&straight[k], &layout, room.memory, k * (u32)Farthest::PIECE);
}

bool ready(void) {
    if (shader) return room.memory;
    paint_start();
    shader = code_own(farthest_code, sizeof farthest_code);
    if (memory_lend(Farthest::ROOM, &room)) small_make(), straight_make();
    return room.memory;
}

void copy_out(u32 columns, u32 rows) {
    DkGpuAddr to = room.gpu + farthest.place();
    gpu_stamp(PAINT_FARTHEST_COPY, 0, columns, rows);
    put([=](DkCmdBuf list) {
        DkImageView view;
        dkImageViewDefaults(&view, &small);
        DkImageRect rect = {0, 0, 0, columns, rows, 1};
        DkCopyBuf target = {to, (u32)Farthest::LINE, rows};
        dkCmdBufBarrier(list, DkBarrier_Fragments, DkInvalidateFlags_Image);
        dkCmdBufCopyImageToBuffer(list, &view, &rect, &target, 0);
    }, call_add({.kind = CALL_PICTURE, .width = columns, .height = rows}));
}

}

void render_far_depth(u64 number) {
    Image *image = pass_scene_depth();
    if (!image || !Farthest::fits(image->surface.width, image->surface.height) || !ready()) return;
    u32 width = image->surface.width, height = image->surface.height, columns = Farthest::cells(width), rows = Farthest::cells(height);
    image_read(image);
    DkResHandle depth = dkMakeTextureHandle(image_whole(image), paint_sampler());
    bool copies = !key_did(SET_FAR_STRAIGHT, option(SET_FAR_STRAIGHT));
    barrier_wanted();
    barrier_place();
    hazards.image(image->marks, Use::Sample);
    paint({.name = PAINT_FARTHEST, .shader = shader, .sizes = {{1 / (float)width, 1 / (float)height}, {(float)columns, (float)rows}, 0, 0, {}}, .width = columns, .height = rows, .pictures = 1, .from = {depth}, .to = {paint_image(copies ? &small : &straight[farthest.turn()])}});
    if (copies) copy_out(columns, rows);
    paint_end();
    farthest.add(number, batch_number, width, height);
}

bool render_far_found(FarDepth *out) { return farthest.newest(room.cpu, out); }
