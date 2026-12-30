#include "../../../base/gpu/pm4/render.h"
#include "runtime.h"

enum { FRAME = 0x1559E80, RESOURCES = 0x155E200, LEVEL_PAGES = 0x1754C10, TEXTURES = 0x19B3A00, LEVEL_BUFFERS = 0x19B8770, HANDED = 0x1AE6150 };
enum { ARENA_START = 0xB0, ARENA_SIZE = 0xC8 };
enum { ID_SMALL_TARGETS = 0xD, ID_BUFFERS = 0xF, ID_TARGETS = 0x11 };

static u64 word(u32 at) { return *(const u64 *)(game_image() + at); }

static const u8 *arena_of(u32 id) { return *(const u8 *const *)(game_image() + HANDED + id * 8); }

static u64 arena_used(u32 id) {
    const u8 *arena = arena_of(id);
    if (!arena) return 0;
    const u64 *ends = (const u64 *)(arena + 0x50);
    return (ends[0] - ends[2]) >> 20;
}

static u64 taken(u32 allocator, u32 shift) { return (word(allocator + 0x58) - word(allocator + 0x60)) << shift >> 20; }

bool gpu_memory_still(u64 at) { return game_image() && at - word(LEVEL_BUFFERS + 0x50) < word(LEVEL_BUFFERS + 0x58) << 8; }

static bool inside(u64 start, u64 room, u64 at, u64 size) { return start && at >= start && at + size <= start + room; }

bool gpu_memory_uncached(u64 at, u64 size) {
    if (!game_image()) return false;
    const u8 *buffers = arena_of(ID_BUFFERS);
    bool level = inside(word(LEVEL_BUFFERS + 0x50), word(LEVEL_BUFFERS + 0x58) << 8, at, size);
    return level || (buffers && inside(*(const u64 *)(buffers + ARENA_START), *(const u64 *)(buffers + ARENA_SIZE), at, size));
}

void game_memory_print(void) {
    if (!game_image()) return;
    say("pools: textures %llu of %llu MB, level pages %llu of %llu MB, level buffers %llu of %llu MB, buffers %llu MB, targets %llu MB, frame at most %llu MB and %llu MB", taken(TEXTURES, 14), word(TEXTURES + 0x58) >> 6,
        word(LEVEL_PAGES + 0x38), word(LEVEL_PAGES + 0x28), taken(LEVEL_BUFFERS, 8), word(LEVEL_BUFFERS + 0x58) >> 12, arena_used(ID_BUFFERS), arena_used(ID_SMALL_TARGETS) + arena_used(ID_TARGETS),
        word(FRAME + 0x4348) >> 20, word(RESOURCES + 0x4348) >> 20);
}
