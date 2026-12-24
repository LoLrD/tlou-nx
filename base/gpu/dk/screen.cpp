#include "dk.h"

#include "system.h"

namespace {

constexpr u32 IMAGES = 3, WIDTH = 1280, HEIGHT = 720;

DkSwapchain swapchain;
DkImage images[IMAGES];
u64 shown;

void start(void) {
    DkImageLayoutMaker about;
    dkImageLayoutMakerDefaults(&about, device);
    about.flags = DkImageFlags_UsageRender | DkImageFlags_UsagePresent | DkImageFlags_Usage2DEngine | DkImageFlags_HwCompression;
    about.format = DkImageFormat_RGBA8_Unorm;
    about.dimensions[0] = WIDTH;
    about.dimensions[1] = HEIGHT;
    DkImageLayout layout;
    dkImageLayoutInitialize(&layout, &about);
    u32 align = dkImageLayoutGetAlignment(&layout), size = ((u32)dkImageLayoutGetSize(&layout) + align - 1) / align * align;
    DkMemBlockMaker memory;
    dkMemBlockMakerDefaults(&memory, device, (size * IMAGES + 0xFFF) & ~0xFFFu);
    memory.flags = DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image;
    DkMemBlock block = dkMemBlockCreate(&memory);
    if (!block) stop("no memory for the screen");
    const DkImage *list[IMAGES];
    for (u32 k = 0; k < IMAGES; ++k) dkImageInitialize(&images[k], &layout, block, k * size), list[k] = &images[k];
    DkSwapchainMaker way;
    dkSwapchainMakerDefaults(&way, device, system_window(), list, IMAGES);
    swapchain = dkSwapchainCreate(&way);
    if (!swapchain) stop("no swapchain");
}

}

void frame_end(const Screen *screen) {
    if (!swapchain) start();
    Image *image = image_screen(screen);
    if (!image) return render_submit();
    render_submit();
    int slot = dkQueueAcquireImage(queue_main(), swapchain);
    barrier_wanted();
    barrier_place();
    DkImageView from, to;
    dkImageViewDefaults(&from, &image->image);
    from.type = DkImageType_2D;
    from.layerCount = 1;
    bool reversed = screen->format & 0x2200;
    if (reversed && image->surface.bits == 32 && image->format != DkImageFormat_RGB10A2_Unorm) from.format = DkImageFormat_BGRA8_Unorm;
    else if (image->format == DkImageFormat_RGBA8_Unorm_sRGB) from.format = DkImageFormat_RGBA8_Unorm;
    dkImageViewDefaults(&to, &images[slot]);
    DkImageRect source = {0, 0, 0, image->surface.width < screen->width ? image->surface.width : screen->width, image->surface.height < screen->height ? image->surface.height : screen->height, 1}, target = {0, 0, 0, WIDTH, HEIGHT, 1};
    dkCmdBufBlitImage(commands(), &from, &source, &to, &target, DkBlitFlag_FilterLinear, 0);
    render_submit();
    dkQueuePresentImage(queue_main(), swapchain, slot);
    if (!shown++) say("the first picture is on the screen");
}
