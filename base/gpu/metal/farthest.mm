#include "paint.h"

#include "../pm4/farthest.h"
#include "../stretch/generated/mac.h"
#include "draw.h"

static id<MTLTexture> small;
static id<MTLBuffer> room;
static Farthest farthest;

static void start(void) {
    if (small) return;
    small = paint_target(MTLPixelFormatR32Float, FAR_COLUMNS, FAR_ROWS);
    room = [device newBufferWithLength:Farthest::ROOM options:MTLResourceStorageModeShared];
}

void render_far_depth(u64 number) {
    @autoreleasepool {
        Image *image = pass_scene_depth();
        if (!image || !Farthest::fits(image->surface.width, image->surface.height)) return;
        start();
        u32 width = image->surface.width, height = image->surface.height;
        paint({.text = farthest_text, .name = "the farthest depth", .sizes = {{1 / (float)width, 1 / (float)height}, {(float)FAR_COLUMNS, (float)FAR_ROWS}, 0, 0, {}}, .from = @[target_view({image, 0}, image->format, 0)], .to = @[small]});
        [blit_encoder() copyFromTexture:small sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(Farthest::cells(width), Farthest::cells(height), 1) toBuffer:room destinationOffset:farthest.place() destinationBytesPerRow:Farthest::cells(width) * sizeof(float) destinationBytesPerImage:0];
        farthest.add(number, batch_number, width, height);
    }
}

bool render_far_found(FarDepth *out) { return room && farthest.newest((const u8 *)room.contents, out); }
