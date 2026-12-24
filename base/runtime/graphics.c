#include "runtime.h"

i32 video_submit(i32 index, i64 argument);

static u64 submits, words;

void graphics_start(void) {}

static void submit(u32 count, u32 *const *lists, const u32 *sizes, const char *kind) {
    for (u32 k = 0; k < count; ++k) {
        u64 number = __atomic_add_fetch(&submits, 1, __ATOMIC_RELAXED);
        __atomic_add_fetch(&words, sizes[k] / 4, __ATOMIC_RELAXED);
        if (number <= 20 || number % 1000 == 0) say("GPU %s %llu: %u bytes at %p, first word %08x", kind, number, sizes[k], (void *)lists[k], lists[k][0]);
    }
}

i32 IMPORT(sceGnmSubmitCommandBuffers)(u32 count, u32 *const *lists, const u32 *sizes, u32 *const *constants, const u32 *constant_sizes) {
    submit(count, lists, sizes, "submit");
    return 0;
}
i32 IMPORT(sceGnmSubmitAndFlipCommandBuffers)(u32 count, u32 *const *lists, const u32 *sizes, u32 *const *constants, const u32 *constant_sizes, i32 handle,
                                              u64 rsp) {
    submit(count, lists, sizes, "submit and flip");
    return video_submit(*(i32 *)(rsp + 8), *(i64 *)(rsp + 24));
}
i32 IMPORT(sceGnmAreSubmitsAllowed)(void) { return 1; }
i32 IMPORT(sceGnmAddEqEvent)(Queue *queue, u64 id, u64 user) { return queue_add(queue, id, FILTER_GRAPHICS, user), 0; }
i32 IMPORT(sceGnmDeleteEqEvent)(Queue *queue, u64 id) { return queue_remove(queue, id, FILTER_GRAPHICS), 0; }
