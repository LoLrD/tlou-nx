#include "calls.h"

#include <algorithm>
#include <deque>
#include <map>
#include <stdio.h>
#include <string.h>
#include <string>
#include <unordered_map>
#include <unordered_set>

#include "../../menu/panel.h"
#include "memory_switch.h"
#include "paint.h"
#include "../pm4/leaving.h"

u64 images_altered;

Moved moved;
Loaned loan;

namespace {

using AmdGpu::DataFormat;
using AmdGpu::NumberFormat;

std::multimap<u64, Image *> images;
std::unordered_multimap<u64, Place> smaller;
std::map<u64, Meta> metas;
std::unordered_map<u64, u32> samplers;
std::unordered_set<u64> loose;
u32 nothing[4][2];
DkImage empty[4];
u64 loads, restarts, stores, made, depths_resized, bytes_total, longest, cleaned, scene_began, cubes_torn, cube_torn, answers, needed, spared_since;
u64 *touched, *touched_blocks;
u16 *pictured;

constexpr u64 PAGES = 1ull << 20, BLOCK = 16, KEEP_FRAMES = 120, CLEAN_FRAMES = 30, LEFT_FRAMES = 3;
constexpr u32 PLAIN = 0x7654, SHOWN = 8, LEAST_STENCIL = 4096, FACES = 6;
constexpr u64 LEAST_SQUEEZED = 128 << 10, MOST_CHECKED = 4 << 20, MOST_SMALL = 64 << 10, MOST_PAINTED = 64 << 10;
constexpr u32 BLUE_BLOCKS = 64, BLUE_TOLD = 32, BLUE_LEAST = 32;
constexpr u32 TENANTS = 4096, TENANTS_SHOWN = 6, CHECKED_TOGETHER = 4, DIFFERENT_SHOWN = 60, DIFFERENT_KEPT = 8, SMALL = 64;
enum Access { READ, WRITE, DRAW };

constexpr u32 RECENT = 2048, ALTERED = 4096, REST = 4, NEAR_SAMPLERS = 64;
struct alignas(64) Recent {
    u32 words[8];
    Image *image;
    u64 order;
    u32 level, frame, altered, page : 20, slot : 12;
} recent[RECENT];
static_assert(sizeof(Recent) == 64 && PAGES <= 1 << 20 && ALTERED <= 1 << 12);
struct Seen {
    const Image *image;
    u32 altered, kind, id;
} seen[RECENT];
struct {
    u64 key;
    u32 id;
} near_samplers[NEAR_SAMPLERS];
u32 altered[ALTERED];
std::vector<Image *> stencilled;
std::map<std::string, u32> writebacks, spared;

u32 slot_of(u64 address) { return (u32)((address >> 8 ^ address >> 20) % ALTERED); }
void alter(u64 address) { ++altered[slot_of(address)], ++images_altered; }

u64 touched_last(u64 at, u64 size) {
    u64 last = 0;
    for (u64 page = at >> 16, end = ((at + size - 1) >> 16) + 1; page < end;) {
        bool whole = ways.looks && page % BLOCK == 0 && end - page >= BLOCK;
        last = std::max(last, whole ? touched_blocks[page % PAGES / BLOCK] : touched[page % PAGES]);
        page += whole ? BLOCK : 1;
    }
    return last;
}

void picture_pages(const Image *image, u16 change) {
    for (u64 page = image->address >> 16; page <= (image->address + image->bytes - 1) >> 16; ++page) pictured[page % PAGES] += change;
}

bool has_pictures(u64 at, u64 size) {
    for (u64 page = at >> 16; page <= (at + size - 1) >> 16; ++page)
        if (pictured[page % PAGES]) return true;
    return false;
}

bool untouched(u64 at, u64 size) {
    static const bool lazy = option(SET_LAZY_PICTURES);
    if (!lazy) return false;
    for (u64 chunk = at / SWITCH_CHUNK * SWITCH_CHUNK; chunk < at + size; chunk += SWITCH_CHUNK)
        if (switch_memory_committed(chunk)) return false;
    return true;
}

u64 fingerprint(u64 at, u64 size) {
    u64 hash = 0xCBF29CE484222325ull ^ memory_writes(at), step = size / 64 & ~7ull, chunk = 0;
    bool zero = false;
    step = step < 8 ? 8 : step;
    for (u64 k = 0; k + 8 <= size; k += step) __builtin_prefetch((const void *)(at + k));
    for (u64 k = 0; k + 8 <= size; k += step) {
        if ((at + k) / SWITCH_CHUNK != chunk) chunk = (at + k) / SWITCH_CHUNK, zero = untouched(at + k, 8);
        hash = (hash ^ (zero ? 0 : *(const u64 *)(at + k))) * 0x100000001B3ull;
    }
    return hash;
}

std::vector<Image *> unchanged_around(u64 at, u64 size);
Leaving<Block, Image> leaving(touched_last, fingerprint, unchanged_around);

bool compressed(DkImageFormat format) { return format >= DkImageFormat_RGB_BC1 && format <= DkImageFormat_RGBA_BC6H_UF16_Float; }
u32 uses(DkImageFormat format, bool depth) {
    if (compressed(format)) return 0;
    if (depth) return DkImageFlags_UsageRender;
    switch (format) {
    case DkImageFormat_RGB565_Unorm: case DkImageFormat_RGB5A1_Unorm: case DkImageFormat_RGBA4_Unorm: return DkImageFlags_Usage2DEngine;
    case DkImageFormat_E5BGR9_Float: return 0;
    default: return DkImageFlags_UsageRender | DkImageFlags_UsageLoadStore | DkImageFlags_Usage2DEngine;
    }
}
bool has_stencil(DkImageFormat format) { return format == DkImageFormat_ZF32_X24S8; }

void views_release(Image *image) {
    for (const View &view : image->views) descriptor_release(view.id);
    image->views.clear();
    image->last = {};
}

struct {
    const Image *screen;
    Shown shown;
    u64 order;
} finished;
bool screen_needed;

void screen_wanted(const char *what) {
    if (!screen_needed) say("screen: the last copy of the game is made again, its picture %s", what);
    screen_needed = true;
    finished = {};
}

struct Tenant {
    const Image *image;
    Room room;
    u64 address, frame;
    u32 width, height;
    DkImageFormat format;
    bool squeezed;
};

struct Looked {
    const Image *image;
    u64 address, order, batch;
    u32 first;
    Block copy;
};

struct Different {
    u32 blocks, wrong, level;
    u8 shown[16], meant[16];
};

std::deque<Tenant> tenants;
std::vector<Looked> looked;
std::unordered_map<const Image *, u64> sums, small_sums, told_orders;
u64 looked_last, pictures_checked, pictures_differ, small_checked, small_spoiled, small_changed;

std::unordered_set<const Image *> redrawn;

bool checks_pictures(void) {
    static const bool on = option(SET_CHECK_PICTURES);
    return on;
}

u32 shrink(u32 size, u32 level) { return std::max(size >> level, 1u); }

bool mends_pictures(void) { return option(SET_MEND_PICTURES); }

u64 sum_of(u64 at, u64 bytes) {
    const u64 *words = (const u64 *)at;
    u64 plain = 0, placed = 0;
    for (u64 k = 0; k < bytes / 8; ++k) plain += words[k], placed += (k + 1) * words[k];
    return plain ^ (placed << 32 | placed >> 32);
}

u32 small_level(const Image *image) {
    u32 k = image->skipped;
    while (k < image->surface.levels && std::max(shrink(image->surface.width, k), shrink(image->surface.height, k)) > SMALL) ++k;
    return k;
}

u64 small_sum(const Image *image) {
    u64 sum = 0;
    for (u32 k = small_level(image); k < image->surface.levels; ++k) sum = sum * 31 + sum_of(image->address + image->levels[k].offset, image->levels[k].slice_size * image->levels[k].slices);
    return sum;
}

void tenant_remember(const Image *image) {
    if (tenants.size() == TENANTS) tenants.pop_front();
    tenants.push_back({image, image->room, image->address, frame_number, image->surface.width, image->surface.height, image->format, image->squeezed});
}

u64 swaps, returns;

void move_back(void);
void lend_back(void);

void retire(Image *image) {
    if (image == moved.empty) moved = {};
    if (image == moved.holder) move_back();
    if (loan.gone(image)) lend_back();
    if (image->is_depth) layers_forget(image);
    if (image == finished.screen || image == finished.shown.image) finished = {};
    alter(image->address);
    if (image->stencil) std::erase(stencilled, image);
    for (u32 k = 1; k < image->surface.levels; ++k) {
        auto parts = smaller.equal_range(image->address + image->levels[k].offset);
        for (auto at = parts.first; at != parts.second;) at = at->second.image == image ? smaller.erase(at) : std::next(at);
    }
    auto range = images.equal_range(image->address);
    for (auto at = range.first; at != range.second; ++at)
        if (at->second == image) {
            images.erase(at);
            break;
        }
    picture_pages(image, -1);
    bytes_total -= image->bytes;
    if (checks_pictures()) sums.erase(image), told_orders.erase(image);
    small_sums.erase(image);
    redrawn.erase(image);
    views_release(image);
    room_give(image->room);
    image_drop(image->image);
    delete image;
}

DkImageView part(const Image *image, u32 level, u32 layer) {
    DkImageView view;
    dkImageViewDefaults(&view, image->image);
    view.type = image->surface.volume ? DkImageType_3D : DkImageType_2D;
    view.mipLevelOffset = (u8)(level - image->skipped);
    view.mipLevelCount = 1;
    if (!image->surface.volume) view.layerOffset = (u16)layer, view.layerCount = 1;
    return view;
}

void copy_whole(const Image *source, const Image *target) {
    gpu_stamp(PAINT_COPY, 0, source->surface.width, source->surface.height);
    barrier_wanted();
    barrier_place();
    for (u32 level = source->skipped; level < source->surface.levels; ++level)
        for (u32 layer = 0; layer < (source->surface.volume ? 1 : source->surface.layers); ++layer) {
            DkImageView a = part(source, level, layer), b = part(target, level, layer);
            DkImageRect rect = {0, 0, 0, shrink(source->surface.width, level), shrink(source->surface.height, level), source->surface.volume ? shrink(source->surface.depth, level) : 1};
            put([=](DkCmdBuf list) { dkCmdBufCopyImage(list, &a, &rect, &b, &rect, 0); }, call_add({.kind = CALL_PICTURE, .width = rect.width, .height = rect.height, .hash = target->address}));
        }
    barrier_wanted();
}

void move_back(void) {
    auto [empty, holder] = moved;
    moved = {};
    ++returns;
    copy_whole(holder, empty);
}

void lend_back(void) {
    ++loan.returned;
    loan.state = Loaned::RETURNED;
    copy_whole(loan.owner, loan.borrower);
}

bool lend_whole(Image *source, Image *target) {
    const Surface &from = source->surface, &to = target->surface;
    if (!source->is_depth || from.layers > 1 || from.levels > 1) return false;
    return key_did(SET_LEND_DEPTH, loan.copied(source, target, ways.lends && from.width == to.width && from.height == to.height, frame_number));
}

bool move_whole(Image *source, Image *target) {
    const Surface &from = source->surface, &to = target->surface;
    if (!ways.swaps || source->is_depth || source->is_screen || target->is_screen || from.volume || from.levels > 1 || from.layers > 1 || from.width != to.width || from.height != to.height) return false;
    if (moved.empty) move_back();
    std::swap(source->image, target->image);
    std::swap(source->room, target->room);
    std::swap(source->views, target->views);
    std::swap(source->last, target->last);
    std::swap(source->marks, target->marks);
    std::swap(source->squeezed, target->squeezed);
    std::swap(source->fresh, target->fresh);
    alter(source->address), alter(target->address);
    pass_forget();
    moved = {source, target};
    ++swaps;
    key_worked(SET_SWAP_COPIES);
    return true;
}

bool shows_colour(DkImageFormat format) { return format == DkImageFormat_RGBA_BC1_sRGB || format == DkImageFormat_RGBA_BC3_sRGB; }

bool is_blue(const u8 *from, u64 size, u32 block) {
    u32 count = 0, red = 0, green = 0, blue = 0;
    for (u64 at = block - 8, step = std::max<u64>(size / block / BLUE_BLOCKS, 1) * block; at + 8 <= size && count < 2 * BLUE_BLOCKS; at += step)
        for (u32 k = 0; k < 2; ++k, ++count) {
            u16 end;
            memcpy(&end, from + at + 2 * k, 2);
            red += end >> 11, green += end >> 5 & 63, blue += end & 31;
        }
    return blue > 6 * count && blue > 5 * red && blue * 63 > green * 62;
}

void blue_look(const Image *image) {
    static u32 told;
    const Surface &surface = image->surface;
    const Level &level = image->levels[image->skipped];
    const u8 *from = (const u8 *)image->address + level.offset;
    u64 size = (u64)level.columns * level.rows * surface.bits / 8;
    if (!shows_colour(image->format) || std::min(surface.width, surface.height) < BLUE_LEAST || told == BLUE_TOLD || !is_blue(from, size, surface.bits / 8)) return;
    const u64 *first = (const u64 *)from, *middle = (const u64 *)(from + (size / 2 & ~7ull));
    ++told;
    say("a picture of colours is blue in the memory of the game: %#llx %ux%u bits %u levels %u, at frame %llu, begins %016llx %016llx, in the middle %016llx %016llx", image->address, surface.width, surface.height, surface.bits, surface.levels, frame_number, first[0], first[1], middle[0], middle[1]);
}

void load(Image *image) {
    image_covered(image), image_used(image);
    if (!image->filled) leaving.finish(image->address, image->bytes), guest_wait(image->address, image->bytes);
    u64 print = image->filled ? 0 : fingerprint(image->address, image->bytes);
    bool zero = !image->filled && untouched(image->address, image->bytes);
    const Surface &surface = image->surface;
    const u8 *from = (const u8 *)image->address;
    redrawn.erase(image);
    if (checks_pictures()) sums[image] = zero || image->filled ? 0 : sum_of(image->address, image->bytes);
    if (mends_pictures() && compressed(image->format)) small_sums[image] = zero || image->filled ? 0 : small_sum(image);
    if (!has_stencil(image->format)) {
        barrier_wanted();
        barrier_place();
        for (u32 k = image->skipped; k < surface.levels; ++k) {
            const Level &level = image->levels[k];
            u64 row = (u64)level.columns * surface.bits / 8, slice = row * level.rows;
            u8 *data;
            Span span = upload_room(slice * level.slices, &data);
            if (image->filled || zero) std::fill_n((u32 *)data, (slice * level.slices + 3) / 4, zero ? 0 : image->fill);
            else for (u32 s = 0; s < level.slices; ++s) surface_read(&surface, &level, from, s, data + slice * s, row);
            if (!zero && picture_loaded(image->address, k, surface.width, surface.height, surface.bits, data, row)) redrawn.insert(image);
            for (u32 s = 0; s < (surface.volume ? 1 : level.slices); ++s) {
                DkImageView view = part(image, k, s);
                DkImageRect rect = {0, 0, 0, shrink(surface.width, k), shrink(surface.height, k), surface.volume ? level.slices : 1};
                DkCopyBuf source = {span.gpu + slice * s, (u32)row, (u32)slice};
                put([=](DkCmdBuf to) { dkCmdBufCopyBufferToImage(to, &source, &view, &rect, 0); }, call_add({.kind = CALL_PICTURE, .width = rect.width, .height = rect.height, .hash = image->address}));
            }
        }
        barrier_wanted();
    }
    if (!zero && !image->filled) blue_look(image);
    image->painted.all();
    image->print = print;
    image->order = ++work_order;
    image->checked = frame_number;
    image->on_gpu = false;
    image->stale = image->fresh = false;
    alter(image->address);
    image->blank_slices = 0;
    image->filled = image->crossed = 0;
    ++loads;
    beside(BESIDE_IMAGES, 1);
}

template <typename Each>
void overlapping(u64 at, u64 size, Each each) {
    if (ways.looks && !has_pictures(at, size)) return;
    for (auto k = images.lower_bound(at > longest ? at - longest : 0); k != images.end() && k->first < at + size; ++k)
        if (k->first + k->second->bytes > at) each(k->second);
}

std::vector<Image *> unchanged_around(u64 at, u64 size) {
    std::vector<Image *> found;
    overlapping(at, size, [&](Image *image) {
        if (image->print && image->print == fingerprint(image->address, image->bytes)) found.push_back(image);
    });
    return found;
}

bool can_store(const Image *image) { return !has_stencil(image->format); }

void copy_out(const Image *image, u32 k, DkGpuAddr to) {
    const Surface &surface = image->surface;
    const Level &level = image->levels[k];
    u64 row = (u64)level.columns * surface.bits / 8, slice = row * level.rows;
    for (u32 s = 0; s < (surface.volume ? 1 : level.slices); ++s) {
        if (!image->painted.has(k, s)) continue;
        DkImageView view = part(image, k, s);
        DkImageRect rect = {0, 0, 0, shrink(surface.width, k), shrink(surface.height, k), surface.volume ? level.slices : 1};
        DkCopyBuf target = {to + slice * s, (u32)row, (u32)slice};
        put([=](DkCmdBuf list) { dkCmdBufCopyImageToBuffer(list, &view, &rect, &target, 0); }, call_add({.kind = CALL_PICTURE, .width = rect.width, .height = rect.height, .hash = image->address}));
    }
}

bool leave(const Image *image) {
    Block room;
    if (!leaving.add(image, &room)) return false;
    image_read(image);
    barrier_wanted();
    barrier_place();
    for (u32 k = 0; k < image->surface.levels; ++k) copy_out(image, k, room.gpu + leaving.start_of(image->surface, image->levels, k));
    return true;
}

std::string look_of(const Image *image) {
    char text[100];
    const Surface &surface = image->surface;
    snprintf(text, sizeof text, "%#llx %ux%u bits %u levels %u format %u tile %u", image->address, surface.width, surface.height, surface.bits, surface.levels, (u32)image->format, surface.tile_mode);
    return text;
}

void store(Image *image, const std::string &reader) {
    if (image->stored == image->order || !can_store(image)) return;
    needed += image->owed == image->order;
    ++writebacks[look_of(image) + reader];
    image_read(image);
    leaving.finish(image->address, image->bytes);
    const Surface &surface = image->surface;
    std::vector<Span> spans;
    barrier_wanted();
    barrier_place();
    for (u32 k = 0; k < surface.levels; ++k) {
        const Level &level = image->levels[k];
        u64 row = (u64)level.columns * surface.bits / 8, slice = row * level.rows;
        u8 *data;
        Span span = upload_room(slice * level.slices, &data);
        spans.push_back(span);
        copy_out(image, k, span.gpu);
    }
    std::vector<u8> plain;
    render_drain();
    for (u32 k = 0; k < surface.levels; ++k) {
        const Level &level = image->levels[k];
        u64 row = (u64)level.columns * surface.bits / 8, slice = row * level.rows;
        plain.assign(spans[k].cpu, spans[k].cpu + slice * level.slices);
        for (u32 s = 0; s < level.slices; ++s)
            if (image->painted.has(k, s)) surface_write(&surface, &level, (u8 *)image->address, s, plain.data() + slice * s, row);
    }
    overlapping(image->address, image->bytes, [](Image *other) { other->print = fingerprint(other->address, other->bytes); });
    image->stored = image->order;
    filled.wrote(image->address, image->bytes);
    ++stores;
}

u64 room_of(const Image *image, u32 level) { return Leaving<Block, Image>::start_of(image->surface, image->levels, level); }

u64 room_between(const Image *image, u32 first, u32 last) { return room_of(image, last) - room_of(image, first); }

bool can_check(const Image *image) {
    return compressed(image->format) && !redrawn.contains(image) && !image->surface.volume && !image->on_gpu && !image->stale && image->used + 2 >= frame_number;
}

bool can_check_whole(const Image *image) { return can_check(image) && room_of(image, image->surface.levels) <= MOST_CHECKED; }

bool can_check_small(const Image *image) {
    if (!can_check(image)) return false;
    u32 first = small_level(image);
    return first < image->surface.levels && room_between(image, first, image->surface.levels) <= MOST_SMALL;
}

void picture_look(const Image *image, u32 first) {
    Looked one = {image, image->address, image->order, batch_number, first, {}};
    if (!memory_lend(room_between(image, first, image->surface.levels), &one.copy)) return;
    barrier_wanted();
    barrier_place();
    for (u32 k = first; k < image->surface.levels; ++k) copy_out(image, k, one.copy.gpu + room_between(image, first, k));
    barrier_wanted();
    looked.push_back(one);
}

std::string bytes_of(const u8 *data) {
    char text[33];
    for (u32 k = 0; k < 16; ++k) snprintf(text + 2 * k, 3, "%02x", data[k]);
    return text;
}

bool shares_room(const Tenant &one, const Image *image) { return one.image != image && one.room.block == image->room.block && one.room.offset < image->room.offset + image->room.size && image->room.offset < one.room.offset + one.room.size; }

void tenants_tell(const Image *image, u32 most) {
    u32 told = 0;
    for (auto one = tenants.rbegin(); one != tenants.rend() && told < most; ++one) {
        if (!shares_room(*one, image)) continue;
        say("  its room had, frame %llu: %#llx %ux%u format %u%s, %#x of %u KB", one->frame, one->address, one->width, one->height, (u32)one->format, one->squeezed ? " compressed" : "", one->room.offset, one->room.size >> 10);
        ++told;
    }
}

void picture_tell(const Image *image) {
    if (told_orders[image] == image->order) return;
    told_orders[image] = image->order;
    auto before = std::find_if(tenants.rbegin(), tenants.rend(), [&](const Tenant &one) { return shares_room(one, image); });
    bool known = before != tenants.rend();
    say("picture %#llx %ux%u format %u levels %u sum %016llx begins %s, room of %#llx format %u%s", image->address, image->surface.width, image->surface.height, (u32)image->format, image->surface.levels, sum_of(image->address, image->bytes), bytes_of((const u8 *)image->address).c_str(), known ? before->address : 0, known ? (u32)before->format : 0, known && before->squeezed ? " compressed" : "");
}

void level_compare(const Image *image, const u8 *copy, u32 first, u32 k, Different &found) {
    const Surface &surface = image->surface;
    const Level &level = image->levels[k];
    u32 block = surface.bits / 8, across = (shrink(surface.width, k) + 3) / 4, down = (shrink(surface.height, k) + 3) / 4;
    u64 row = (u64)level.columns * block, slice = row * level.rows;
    std::vector<u8> meant(slice);
    for (u32 s = 0; s < level.slices; ++s) {
        surface_read(&surface, &level, (const u8 *)image->address, s, meant.data(), row);
        const u8 *shown = copy + room_between(image, first, k) + slice * s;
        for (u32 y = 0; y < down; ++y)
            for (u32 x = 0; x < across; ++x) {
                u64 at = row * y + (u64)block * x;
                ++found.blocks;
                if (!memcmp(shown + at, meant.data() + at, block) || found.wrong++) continue;
                found.level = k;
                memcpy(found.shown, shown + at, block), memcpy(found.meant, meant.data() + at, block);
            }
    }
}

void different_keep(const Image *image, const std::vector<u8> &copy) {
    if (pictures_differ > DIFFERENT_KEPT) return;
    char path[1024];
    snprintf(path, sizeof path, "%s/spoiled-%llu-%llx-%ux%u-%u.bin", host_user_folder(), pictures_differ, image->address, image->surface.width, image->surface.height, (u32)image->format);
    FILE *file = fopen(path, "wb");
    if (!file) return say("  its bytes are not kept, no file %s", path);
    fwrite(copy.data(), 1, copy.size(), file);
    fclose(file);
}

void different_tell(const Image *image, const Different &found, const std::vector<u8> &copy, bool same) {
    if (++pictures_differ > DIFFERENT_SHOWN) return;
    say("PICTURE DIFFERS: %#llx %ux%u format %u, %u of %u blocks, first in level %u: the GPU has %s, the game %s; the game %s since it was loaded; loaded at %llu of %llu, room %u+%#x of %u KB", image->address, image->surface.width, image->surface.height, (u32)image->format, found.wrong, found.blocks, found.level, bytes_of(found.shown).c_str(), bytes_of(found.meant).c_str(), same ? "left it alone" : "changed it", image->order, work_order, image->room.block, image->room.offset, image->room.size >> 10);
    tenants_tell(image, TENANTS_SHOWN);
    different_keep(image, copy);
}

bool copy_differs(const Image *image, const Looked &one, std::vector<u8> &copy, Different &found) {
    copy.assign(one.copy.cpu, one.copy.cpu + room_between(image, one.first, image->surface.levels));
    for (u32 k = one.first; k < image->surface.levels; ++k) level_compare(image, copy.data(), one.first, k, found);
    return found.wrong;
}

void small_compare(Image *image, const Looked &one) {
    std::vector<u8> copy;
    Different found = {};
    ++small_checked;
    if (!copy_differs(image, one, copy, found)) return;
    auto sum = small_sums.find(image);
    bool same = sum == small_sums.end() || sum->second == small_sum(image);
    if (same) ++small_spoiled, different_tell(image, found, copy, true);
    else ++small_changed;
    load(image);
}

void whole_compare(Image *image, const Looked &one) {
    std::vector<u8> copy;
    Different found = {};
    ++pictures_checked;
    picture_tell(image);
    if (copy_differs(image, one, copy, found)) different_tell(image, found, copy, sums[image] == sum_of(image->address, image->bytes)), load(image);
}

void picture_compare(const Looked &one) {
    auto range = images.equal_range(one.address);
    auto at = std::find_if(range.first, range.second, [&](const auto &entry) { return entry.second == one.image; });
    if (at == range.second) return;
    Image *image = at->second;
    if (image->order != one.order || image->stale || fingerprint(image->address, image->bytes) != image->print) return;
    if (checks_pictures()) whole_compare(image, one);
    else small_compare(image, one);
}

void pictures_check(void) {
    std::vector<Looked> ready;
    std::copy_if(looked.begin(), looked.end(), std::back_inserter(ready), [](const Looked &one) { return one.batch <= batch_done(); });
    std::erase_if(looked, [](const Looked &one) { return one.batch <= batch_done(); });
    for (const Looked &one : ready) picture_compare(one), memory_return(one.copy);
    if (looked.size() >= CHECKED_TOGETHER) return;
    auto next = std::find_if(images.upper_bound(looked_last), images.end(), [](const auto &entry) { return checks_pictures() ? can_check_whole(entry.second) : can_check_small(entry.second); });
    looked_last = next == images.end() ? 0 : next->first;
    if (next != images.end()) picture_look(next->second, checks_pictures() ? next->second->skipped : small_level(next->second));
}

bool memory_older(const Image *image) {
    if (!image->on_gpu || image->stale || image->order != touched_last(image->address, image->bytes) || !guest_present(image->address, image->bytes)) return false;
    return !image->print || fingerprint(image->address, image->bytes) == image->print;
}

bool unsaved(const Image *image) { return image->stored != image->order && can_store(image) && memory_older(image); }

bool paints_on(const Image *image) {
    if (!image->on_gpu || image->is_depth || image->stale || image->bytes > MOST_PAINTED || !guest_present(image->address, image->bytes)) return false;
    bool newest = true;
    overlapping(image->address, image->bytes, [&](const Image *other) { newest &= other == image || !other->on_gpu || other->order < image->order; });
    return key_did(SET_KEEP_PAINTED, option(SET_KEEP_PAINTED) && newest && (!image->print || fingerprint(image->address, image->bytes) == image->print));
}

u64 frames_kept(const Image *image) {
    bool left = image->on_gpu && image->used < scene_began && (can_store(image) || !memory_older(image));
    return left ? LEFT_FRAMES : KEEP_FRAMES;
}

void clean(void) {
    static const bool late = option(SET_LATE_WRITE_BACK);
    bool full = false;
    leaving.step();
    layers_step();
    if (checks_pictures() || mends_pictures()) pictures_check();
    if (frame_number < cleaned + CLEAN_FRAMES) return;
    cleaned = frame_number;
    std::vector<Image *> old;
    for (auto &[at, image] : images)
        if (image->used + frames_kept(image) < frame_number && !paints_on(image)) old.push_back(image);
    for (Image *image : old) {
        if (unsaved(image)) {
            if (!late) store(image, " leaves");
            else if (full || !leave(image)) {
                full = true;
                continue;
            }
        }
        retire(image);
    }
    if (full) cleaned = frame_number + 1 - CLEAN_FRAMES;
}

void leave_out(Image *source, const Image *reader) {
    if (source->stored == source->order || !can_store(source)) return;
    source->owed = source->order;
    ++spared[look_of(source) + " is read as " + look_of(reader)];
}

void refresh(Image *image, Access access) {
    image->used = frame_number;
    if (access == READ && image->fresh) return load(image);
    if (access == READ && touched_last(image->address, image->bytes) > std::max(image->order, image->seen)) {
        Image *newest = nullptr;
        overlapping(image->address, image->bytes, [&](Image *other) {
            if (other != image && other->on_gpu && other->order > image->order && (!newest || other->order > newest->order)) newest = other;
        });
        bool whole = newest && newest->address <= image->address && newest->address + newest->bytes >= image->address + image->bytes;
        image->seen = work_order;
        if (newest && (!image->on_gpu || whole)) {
            if (newest->order > image->filled) image->filled = 0;
            if (key_did(SET_SKIP_FILLED_COPIES, ways.filled && image->filled && newest->stale)) leave_out(newest, image);
            else store(newest, " is read as " + look_of(image));
            return load(image);
        }
    }
    if (image->stale) {
        if (image->owed == image->order) store(image, " is needed after all");
        return load(image);
    }
    if (image->checked == frame_number) return;
    image->checked = frame_number;
    if (image->crossed) {
        bool replaced = ways.cleared && (access != READ || image->order > image->crossed_after);
        if (replaced && batch_done() < image->crossed) return;
        image->crossed = 0;
        if (replaced) return void(image->print = fingerprint(image->address, image->bytes));
    }
    if (image->answered) {
        if (access != READ || batch_done() < image->answered) return;
        image->answered = 0;
    }
    if (fingerprint(image->address, image->bytes) != image->print) image->changes = true, load(image);
}

bool rests(const Image *image) {
    bool steady = !image->on_gpu && !image->is_target && !image->changes && image->used + 1 >= frame_number;
    return key_did(SET_REST_PICTURES, steady && option(SET_REST_PICTURES) && (frame_number + slot_of(image->address)) % REST);
}

u32 skip_of(const Image *image) {
    static const u64 smallest = skip_level_from();
    const Surface &surface = image->surface;
    return smallest && compressed(image->format) && surface.levels > 1 && !surface.volume && std::max(surface.width, surface.height) >= smallest;
}

bool squeezing(void) {
    static const bool on = option(SET_SQUEEZE_TARGETS);
    return on;
}

bool can_squeeze(const Image *image) {
    const Surface &surface = image->surface;
    return squeezing() && image->is_target && !surface.volume && surface.levels == 1 && surface.bits >= 32 && image->bytes >= LEAST_SQUEEZED && !loose.contains(image->address);
}

void create(Image *image, bool depth) {
    alter(image->address);
    const Surface &surface = image->surface;
    image->skipped = skip_of(image);
    DkImageLayoutMaker about;
    dkImageLayoutMakerDefaults(&about, device);
    about.type = surface.volume ? DkImageType_3D : DkImageType_2DArray;
    about.format = image->format;
    about.dimensions[0] = shrink(surface.width, image->skipped);
    about.dimensions[1] = shrink(surface.height, image->skipped);
    about.dimensions[2] = surface.volume ? surface.depth : surface.layers;
    about.mipLevels = surface.levels - image->skipped;
    about.flags = uses(image->format, depth);
    image->squeezed = can_squeeze(image);
    image->fresh = false;
    if (image->squeezed) about.flags |= DkImageFlags_HwCompression;
    if (squeezing()) barrier_wanted();
    constexpr u32 GOB_ROWS = 8;
    if (!surface.volume && about.dimensions[1] <= GOB_ROWS * (compressed(image->format) ? 4 : 1)) about.flags |= DkImageFlags_CustomTileSize, about.tileSize = DkTileSize_OneGob;
    DkImageLayout layout;
    dkImageLayoutInitialize(&layout, &about);
    image->room = room_take((u32)dkImageLayoutGetSize(&layout), dkImageLayoutGetAlignment(&layout));
    image->image = new DkImage();
    dkImageInitialize(image->image, &layout, room_block(image->room), image->room.offset);
    if (checks_pictures() || mends_pictures()) tenant_remember(image);
}

bool fits(const Image *image, const Surface &wanted, const Level &level, bool depth) {
    const Surface &have = image->surface;
    return have.bits == wanted.bits && have.block == wanted.block && have.volume == wanted.volume && image->levels[0].pitch == level.pitch && image->levels[0].height == level.height && have.levels >= wanted.levels &&
           have.layers >= wanted.layers && have.depth >= wanted.depth && have.tile_mode == wanted.tile_mode && (!depth || image->is_depth);
}

void bytes_change(Image *image) {
    picture_pages(image, -1);
    image->bytes = surface_layout(&image->surface, image->levels);
    picture_pages(image, 1);
}

void resize(Image *image, const Surface &wanted) {
    image_used(image);
    image->used = frame_number;
    Image before = *image;
    image->surface.width = wanted.width;
    image->surface.height = wanted.height;
    image->surface.layers = std::max(image->surface.layers, wanted.layers);
    create(image, image->is_depth);
    pass_forget();
    if (image->is_depth) layers_empty(image);
    if (compressed(image->format)) {
        bytes_change(image);
        views_release(image);
        room_give(before.room);
        image_drop(before.image);
        return load(image);
    }
    barrier_wanted();
    barrier_place();
    for (u32 k = 0; k < before.surface.levels; ++k)
        for (u32 s = 0; s < before.surface.layers; ++s) {
            DkImageView from = part(&before, k, s), to = part(image, k, s);
            DkImageRect rect = {0, 0, 0, std::min(shrink(before.surface.width, k), shrink(wanted.width, k)), std::min(shrink(before.surface.height, k), shrink(wanted.height, k)), 1};
            put([=](DkCmdBuf list) { dkCmdBufCopyImage(list, &from, &rect, &to, &rect, 0); }, call_add({.kind = CALL_PICTURE, .width = rect.width, .height = rect.height, .hash = image->address}));
        }
    barrier_wanted();
    bytes_change(image);
    longest = std::max(longest, image->bytes);
    bytes_total += image->bytes - before.bytes;
    views_release(image);
    room_give(before.room);
    image_drop(before.image);
    image->print = fingerprint(image->address, image->bytes);
}

void loosen(Image *image) {
    loose.insert(image->address);
    resize(image, image->surface);
}

template <typename Suits>
Image *newest_at(u64 address, Suits suits) {
    Image *newest = nullptr;
    auto range = images.equal_range(address);
    for (auto at = range.first; at != range.second; ++at)
        if (suits(at->second) && (!newest || at->second->order > newest->order)) newest = at->second;
    return newest;
}

Place find(u64 address, const Surface &wanted, DkImageFormat format, bool depth, bool exact, Access access) {
    Level levels[MAX_LEVELS];
    u64 bytes = surface_layout(&wanted, levels);
    if (format == DkImageFormat_RGBA8_Unorm_sRGB) format = DkImageFormat_RGBA8_Unorm;
    if (access != READ && wanted.levels == 1 && !depth) {
        Place best = {};
        auto parts = smaller.equal_range(address);
        for (auto at = parts.first; at != parts.second; ++at)
            if (at->second.image->surface.bits == wanted.bits && at->second.image->levels[at->second.level].pitch == levels[0].pitch && (!best.image || at->second.image->used > best.image->used)) best = at->second;
        if (best.image) return best;
        Image *whole = newest_at(address, [&](const Image *image) { return image->surface.levels > 1 && !image->surface.volume && fits(image, wanted, levels[0], depth); });
        if (whole) return {whole, 0};
    }
    auto layered = [&](const Image *image) {
        Surface there = wanted;
        if (depth) there.layers = std::min(wanted.layers, image->surface.layers);
        return there;
    };
    if (Image *image = newest_at(address, [&](const Image *one) { return fits(one, layered(one), levels[0], depth); })) {
        if (layered(image).layers < wanted.layers) {
            Surface there = image->surface;
            there.layers = wanted.layers;
            resize(image, there);
        }
        if (exact && (image->surface.width != wanted.width || image->surface.height != wanted.height) && !image->surface.volume) resize(image, wanted);
        return {image, 0};
    }
    if (!bytes || !guest_present(address, bytes)) return {};
    if (access == READ) images_flush(address, bytes);
    Image *image = new Image();
    image->address = address;
    image->bytes = bytes;
    image->surface = wanted;
    memcpy(image->levels, levels, sizeof levels);
    image->format = format;
    image->is_depth = depth;
    image->is_target = access == DRAW;
    create(image, depth);
    images.emplace(address, image);
    picture_pages(image, 1);
    if (!wanted.block && !wanted.volume)
        for (u32 k = 1; k < wanted.levels; ++k) smaller.emplace(address + levels[k].offset, Place{image, k});
    longest = std::max(longest, bytes);
    bytes_total += bytes;
    ++made;
    image->used = frame_number;
    bool array = depth && wanted.layers > 1;
    if (access == READ || (!array && touched_last(address, bytes) == 0)) load(image);
    else image->fresh = image->squeezed, image->print = fingerprint(address, bytes), image->order = work_order, image->checked = frame_number;
    return {image, 0};
}

DkImageSwizzle channel(u32 select) {
    switch (select) {
    case 0: return DkImageSwizzle_Zero;
    case 1: return DkImageSwizzle_One;
    case 5: return DkImageSwizzle_Green;
    case 6: return DkImageSwizzle_Blue;
    case 7: return DkImageSwizzle_Alpha;
    default: return DkImageSwizzle_Red;
    }
}

u32 view(Image *image, View wanted) {
    if (image->last.same(wanted)) return image->last.id;
    for (const View &have : image->views)
        if (have.same(wanted)) return image->last = have, have.id;
    DkImageView about;
    dkImageViewDefaults(&about, image->image);
    about.type = wanted.type;
    about.format = wanted.format;
    for (u32 k = 0; k < 4; ++k) about.swizzle[k] = channel(wanted.swizzle >> 4 * k & 7);
    about.dsSource = wanted.stencil ? DkDsSource_Stencil : DkDsSource_Depth;
    about.mipLevelOffset = (u8)wanted.level;
    about.mipLevelCount = (u8)wanted.levels;
    if (wanted.type != DkImageType_3D) about.layerOffset = (u16)wanted.layer, about.layerCount = (u16)wanted.layers;
    wanted.id = descriptor_image(about, wanted.storage);
    image->views.push_back(wanted);
    image->last = wanted;
    return wanted.id;
}

void stencil_place(Image *image, u64 at) {
    if (image->stencil == at) return;
    if (!image->stencil) stencilled.push_back(image);
    image->stencil = at;
    alter(at);
}

bool stencil_copy(u64 to, u64 from) {
    Image *source = nullptr, *twin = nullptr;
    for (Image *image : stencilled)
        if (image->is_depth && image->on_gpu && image->stencil == from && (!source || image->order > source->order)) source = image;
    if (!source) return false;
    for (auto &[start, image] : images)
        if (image->on_gpu && image->twin == source->order && (!twin || image->order > twin->order)) twin = image;
    if (twin) stencil_place(twin, to);
    return twin;
}

DkImageType type_of(u32 view_type) { return view_type == 11 ? DkImageType_Cubemap : view_type == 10 ? DkImageType_3D : view_type == 9 || view_type == 8 ? DkImageType_2D : DkImageType_2DArray; }

}

DkImageFormat color_format(DataFormat data, NumberFormat number) {
    bool srgb = number == NumberFormat::Srgb, snorm = number == NumberFormat::Snorm, real = number == NumberFormat::Float, whole = number == NumberFormat::Uint, negative = number == NumberFormat::Sint;
    switch (data) {
    case DataFormat::Format8: return whole ? DkImageFormat_R8_Uint : negative ? DkImageFormat_R8_Sint : snorm ? DkImageFormat_R8_Snorm : DkImageFormat_R8_Unorm;
    case DataFormat::Format16: return real ? DkImageFormat_R16_Float : whole ? DkImageFormat_R16_Uint : negative ? DkImageFormat_R16_Sint : snorm ? DkImageFormat_R16_Snorm : DkImageFormat_R16_Unorm;
    case DataFormat::Format8_8: return whole ? DkImageFormat_RG8_Uint : negative ? DkImageFormat_RG8_Sint : snorm ? DkImageFormat_RG8_Snorm : DkImageFormat_RG8_Unorm;
    case DataFormat::Format32: return whole ? DkImageFormat_R32_Uint : negative ? DkImageFormat_R32_Sint : DkImageFormat_R32_Float;
    case DataFormat::Format16_16: return real ? DkImageFormat_RG16_Float : whole ? DkImageFormat_RG16_Uint : negative ? DkImageFormat_RG16_Sint : snorm ? DkImageFormat_RG16_Snorm : DkImageFormat_RG16_Unorm;
    case DataFormat::Format10_11_11: case DataFormat::Format11_11_10: return DkImageFormat_RG11B10_Float;
    case DataFormat::Format2_10_10_10: case DataFormat::Format10_10_10_2: return whole ? DkImageFormat_RGB10A2_Uint : DkImageFormat_RGB10A2_Unorm;
    case DataFormat::Format8_8_8_8:
        return whole ? DkImageFormat_RGBA8_Uint : negative ? DkImageFormat_RGBA8_Sint : snorm ? DkImageFormat_RGBA8_Snorm : srgb ? DkImageFormat_RGBA8_Unorm_sRGB : DkImageFormat_RGBA8_Unorm;
    case DataFormat::Format32_32: return whole ? DkImageFormat_RG32_Uint : negative ? DkImageFormat_RG32_Sint : DkImageFormat_RG32_Float;
    case DataFormat::Format16_16_16_16:
        return real ? DkImageFormat_RGBA16_Float : whole ? DkImageFormat_RGBA16_Uint : negative ? DkImageFormat_RGBA16_Sint : snorm ? DkImageFormat_RGBA16_Snorm : DkImageFormat_RGBA16_Unorm;
    case DataFormat::Format32_32_32_32: return whole ? DkImageFormat_RGBA32_Uint : negative ? DkImageFormat_RGBA32_Sint : DkImageFormat_RGBA32_Float;
    case DataFormat::Format5_6_5: return DkImageFormat_RGB565_Unorm;
    case DataFormat::Format1_5_5_5: case DataFormat::Format5_5_5_1: return DkImageFormat_RGB5A1_Unorm;
    case DataFormat::Format4_4_4_4: return DkImageFormat_RGBA4_Unorm;
    case DataFormat::Format5_9_9_9: return DkImageFormat_E5BGR9_Float;
    case DataFormat::FormatBc1: return srgb ? DkImageFormat_RGBA_BC1_sRGB : DkImageFormat_RGBA_BC1;
    case DataFormat::FormatBc2: return srgb ? DkImageFormat_RGBA_BC2_sRGB : DkImageFormat_RGBA_BC2;
    case DataFormat::FormatBc3: return srgb ? DkImageFormat_RGBA_BC3_sRGB : DkImageFormat_RGBA_BC3;
    case DataFormat::FormatBc4: return snorm ? DkImageFormat_R_BC4_Snorm : DkImageFormat_R_BC4_Unorm;
    case DataFormat::FormatBc5: return snorm ? DkImageFormat_RG_BC5_Snorm : DkImageFormat_RG_BC5_Unorm;
    case DataFormat::FormatBc6: return snorm ? DkImageFormat_RGBA_BC6H_SF16_Float : DkImageFormat_RGBA_BC6H_UF16_Float;
    case DataFormat::FormatBc7: return srgb ? DkImageFormat_RGBA_BC7_Unorm_sRGB : DkImageFormat_RGBA_BC7_Unorm;
    default: return DkImageFormat_None;
    }
}

void images_start(void) {
    touched = (u64 *)calloc(PAGES, 8);
    touched_blocks = (u64 *)calloc(PAGES / BLOCK, 8);
    pictured = (u16 *)calloc(PAGES, 2);
    static const DkImageType types[4] = {DkImageType_2D, DkImageType_2DArray, DkImageType_3D, DkImageType_Cubemap};
    u8 *data;
    Span black = upload_room(256, &data);
    memset(data, 0, 256);
    for (u32 k = 0; k < 4; ++k) {
        DkImageLayoutMaker about;
        dkImageLayoutMakerDefaults(&about, device);
        about.type = types[k];
        about.format = DkImageFormat_RGBA8_Unorm;
        about.flags = DkImageFlags_UsageLoadStore;
        about.dimensions[0] = about.dimensions[1] = about.dimensions[2] = 1;
        DkImageLayout layout;
        dkImageLayoutInitialize(&layout, &about);
        Room room = room_take((u32)dkImageLayoutGetSize(&layout), dkImageLayoutGetAlignment(&layout));
        dkImageInitialize(&empty[k], &layout, room_block(room), room.offset);
        DkImageView view;
        dkImageViewDefaults(&view, &empty[k]);
        DkImageRect rect = {0, 0, 0, 1, 1, types[k] == DkImageType_Cubemap ? FACES : 1};
        DkCopyBuf source = {black.gpu, 0, 0};
        put([=](DkCmdBuf to) { dkCmdBufCopyBufferToImage(to, &source, &view, &rect, 0); }, call_add({.kind = CALL_PICTURE, .width = 1, .height = 1}));
        nothing[k][0] = descriptor_image(view, false);
        nothing[k][1] = descriptor_image(view, true);
    }
    DkSampler plain;
    dkSamplerDefaults(&plain);
    descriptor_sampler(plain);
    barrier_wanted();
}

u32 image_null(u32 view_type, bool storage) {
    DkImageType type = type_of(view_type);
    return nothing[type == DkImageType_2D ? 0 : type == DkImageType_2DArray ? 1 : type == DkImageType_3D ? 2 : 3][storage];
}

static void depth_resize(Image *image, const Surface &wanted) {
    Level levels[MAX_LEVELS];
    surface_layout(&wanted, levels);
    if (levels[0].height == image->levels[0].height) resize(image, wanted), ++depths_resized;
}

static Place image_search(const u32 *words, bool written, bool *kept) {
    AmdGpu::Image about;
    memcpy(&about, words, 32);
    DataFormat data = about.GetDataFmt();
    DkImageFormat format = color_format(data, about.GetNumberFmt());
    if (format == DkImageFormat_None || about.NumSamples() > 1) return {};
    Surface surface = {};
    surface.width = (u32)about.width + 1;
    surface.height = (u32)about.height + 1;
    surface.volume = about.GetType() == AmdGpu::ImageType::Color3D;
    surface.depth = surface.volume ? (u32)about.depth + 1 : 1;
    surface.pitch = about.Pitch();
    surface.levels = std::min(std::max((u32)about.NumLevels(), 1u), 16u);
    surface.layers = surface.volume ? 1 : std::max((u32)about.NumLayers(), 1u);
    surface.bits = format_bits((u32)data);
    surface.block = format_block((u32)data);
    surface.tile_mode = (u32)about.GetTileMode();
    surface.pow2 = about.pow2pad;
    u64 address = about.Address();
    auto range = images.equal_range(address);
    Image *newest = nullptr;
    for (auto at = range.first; at != range.second; ++at)
        if (at->second->on_gpu && (!newest || at->second->order > newest->order)) newest = at->second;
    if (newest && newest->is_depth && !written && newest->surface.pitch == surface.pitch && newest->surface.bits == surface.bits && !newest->stale) {
        if (newest->surface.width != surface.width || newest->surface.height != surface.height) depth_resize(newest, surface);
        return newest->used = frame_number, Place{newest, 0};
    }
    Image *owner = nullptr;
    if (surface.bits == 8)
        for (Image *image : stencilled)
            if (image->is_depth && image->stencil == address && (!owner || image->order > owner->order)) owner = image;
    *kept = !owner;
    if (owner && (!newest || owner->order > newest->order)) return owner->used = frame_number, Place{owner, 0};
    Access access = written ? WRITE : READ;
    Place place = find(address, surface, format, false, true, access);
    if (place.image) refresh(place.image, access);
    return place;
}

static u32 image_place(const u32 *words) {
    u64 hash = 0;
    for (u32 k = 0; k < 4; ++k) hash = (hash ^ ((const u64 *)words)[k]) * 0x9E3779B97F4A7C15ull, hash ^= hash >> 32;
    return hash % RECENT;
}

static Place image_kept(const u32 *words, u32 at) {
    bool kept = true;
    Recent &last = recent[at];
    Image *image = last.image;
    bool same = image && altered[last.slot] == last.altered && !memcmp(last.words, words, sizeof last.words) && !image->stale && !image->is_screen;
    if (same && touched[last.page] <= last.order && touched_last(image->address, image->bytes) <= last.order) {
        u32 kept_at = ways.looks && !image->is_depth ? at + 1 : 0;
        if (last.frame == (u32)frame_number) return {image, last.level, kept_at};
        if (key_did(SET_KEEP_IMAGES, ways.images && !image->is_depth)) {
            if (rests(image)) image->used = frame_number;
            else refresh(image, READ);
            last.frame = (u32)frame_number, last.order = work_order, last.altered = altered[last.slot];
            return {image, last.level, kept_at};
        }
    }
    seen[at] = {};
    Place place = image_search(words, false, &kept);
    if (place.image && place.image->is_screen) screen_wanted("is read");
    if (!place.image || !kept) return place;
    AmdGpu::Image about;
    memcpy(&about, words, 32);
    memcpy(last.words, words, sizeof last.words);
    last.page = (about.Address() >> 16) % PAGES, last.slot = slot_of(about.Address()), last.altered = altered[last.slot];
    last.image = place.image, last.level = place.level, last.frame = (u32)frame_number, last.order = work_order;
    return place;
}

Place image_of(const u32 *words, bool written) {
    if (!written) return image_kept(words, image_place(words));
    bool kept = true;
    Place place = image_search(words, true, &kept);
    if (place.image && place.image->squeezed) loosen(place.image);
    return place;
}

void image_painted(Image *image, u32 level, u32 layer, u32 layers) { image->surface.volume ? image->painted.add(level) : image->painted.add(level, layer, layers); }

bool is_stencil(const Image *image, u64 at) { return image->stencil == at && image->stencil != image->address; }

Image *image_held(Image *image, const u32 *words, u64 hash) {
    if (!image->is_depth) return image;
    AmdGpu::Image about;
    memcpy(&about, words, 32);
    return loan.read(image, is_stencil(image, about.Address()) ? gpu_shader_stencil(hash) : 0, frame_number);
}

static u32 view_make(const Place &place, const u32 *words, const gcn_image_binding &binding, u32 level) {
    Image *image = place.image;
    AmdGpu::Image about;
    memcpy(&about, words, 32);
    View wanted = {};
    wanted.type = type_of(binding.view_type);
    bool cube = wanted.type == DkImageType_Cubemap;
    if (cube && ((u32)about.base_array + FACES > image->surface.layers || image->surface.width != image->surface.height)) {
        ++cubes_torn, cube_torn = about.Address();
        return image_null(binding.view_type, false);
    }
    wanted.format = color_format(about.GetDataFmt(), about.GetNumberFmt());
    u32 levels = image->surface.levels - image->skipped, first = place.level + about.base_level + level;
    wanted.level = std::min(first > image->skipped ? first - image->skipped : 0, levels - 1);
    wanted.levels = binding.is_storage || binding.num_bindings > 1 ? 1 : std::min<u32>(about.NumViewLevels(binding.is_array), levels - wanted.level);
    wanted.layer = image->surface.volume ? 0 : std::min((u32)about.base_array, image->surface.layers - 1);
    wanted.layers = cube ? FACES : wanted.type == DkImageType_2DArray ? std::min<u32>(about.NumViewLayers(binding.is_array), image->surface.layers - wanted.layer) : 1;
    wanted.storage = binding.is_storage;
    if (wanted.storage && wanted.format == DkImageFormat_RGBA8_Unorm_sRGB) wanted.format = DkImageFormat_RGBA8_Unorm;
    auto select = about.DstSelect();
    wanted.swizzle = binding.is_storage ? PLAIN : (u32)select.r | (u32)select.g << 4 | (u32)select.b << 8 | (u32)select.a << 12;
    if (image->is_depth) {
        wanted.stencil = is_stencil(image, about.Address());
        wanted.format = image->format;
        u32 only = 0;
        for (u32 k = 0; k < 4; ++k) only |= ((wanted.swizzle >> 4 * k & 7) == 1 ? 1 : (wanted.swizzle >> 4 * k & 7) == 0 ? 0 : 4) << 4 * k;
        wanted.swizzle = only;
    }
    if (wanted.storage) image_painted(image, wanted.level + image->skipped, wanted.layer, wanted.layers);
    if (image->surface.volume) wanted.type = DkImageType_3D;
    if (!image->surface.volume && wanted.type == DkImageType_3D) wanted.type = DkImageType_2D;
    return view(loan.holder(image), wanted);
}

u32 image_view(const Place &place, const u32 *words, const gcn_image_binding &binding, u32 level) {
    if (!place.kept) return view_make(place, words, binding, level);
    Seen &last = seen[place.kept - 1];
    u32 now = altered[recent[place.kept - 1].slot], kind = 1u << 31 | (u32)binding.view_type << 8 | level << 4 | (binding.num_bindings > 1) << 1 | (u32)binding.is_array;
    if (last.image != place.image || last.altered != now || last.kind != kind) last = {place.image, now, kind, view_make(place, words, binding, level)};
    return last.id;
}

u32 image_whole(Image *image) { return view(image, {.format = image->format, .type = DkImageType_2D, .levels = 1, .layers = 1, .swizzle = PLAIN}); }

DkImageView target_view(const Place &place, DkImageFormat format, u32 layer) {
    Image *image = place.image;
    image_painted(image, place.level, std::min(layer, image->surface.layers - 1), 1);
    DkImageView about;
    dkImageViewDefaults(&about, image->image);
    about.format = format;
    about.mipLevelOffset = (u8)place.level;
    about.mipLevelCount = 1;
    if (image->surface.volume) return about;
    about.type = DkImageType_2D;
    about.layerOffset = (u16)std::min(layer, image->surface.layers - 1);
    about.layerCount = 1;
    return about;
}

static bool starts_clean(const AmdGpu::ColorBuffer &target, const Image *image) {
    const Surface &surface = image->surface;
    return !surface.volume && surface.levels == 1 && surface.layers == 1 && target.info.fast_clear && target.CmaskAddress() && meta_waiting(target.CmaskAddress(), 1);
}

static void image_restart(Image *image) {
    image_covered(image), image_used(image);
    image->used = frame_number;
    image->stale = false;
    image->filled = 0;
    ++restarts;
}

Place image_color(const AmdGpu::ColorBuffer &target, u32 width, u32 height) {
    DataFormat data = target.GetDataFmt();
    DkImageFormat format = color_format(data, target.GetNumberFmt());
    if (format == DkImageFormat_None) return {};
    Surface surface = {};
    surface.pitch = target.Pitch();
    surface.width = std::min(surface.pitch, width);
    surface.height = target.Height();
    if (height < surface.height && height + 128 > surface.height) surface.height = height;
    surface.depth = surface.levels = 1;
    surface.layers = target.BaseSlice() + 1;
    surface.bits = format_bits((u32)data);
    surface.tile_mode = (u32)target.GetTileMode();
    Place place = find(target.Address(), surface, format, false, false, DRAW);
    if (!place.image) return place;
    bool clean = starts_clean(target, place.image);
    if (clean) place.image->owed = 0;
    if (clean && ways.cleared && place.image->stale && place.image->surface.width <= width && place.image->surface.height <= height) image_restart(place.image);
    else refresh(place.image, WRITE);
    return place;
}

Image *image_depth(const AmdGpu::Regs &registers, u32 width, u32 height) {
    const AmdGpu::DepthBuffer &depth = registers.depth_buffer;
    if (!depth.DepthValid()) return nullptr;
    bool half = depth.z_info.format == AmdGpu::DepthBuffer::ZFormat::Z16, stencil = depth.StencilValid();
    Surface surface = {};
    surface.pitch = depth.Pitch();
    surface.width = std::min(surface.pitch, width);
    surface.height = depth.Height();
    if (height < surface.height && height + 128 > surface.height) surface.height = height;
    surface.depth = surface.levels = 1;
    surface.layers = std::max<u32>(registers.depth_view.slice_start + 1, game_layers(depth.DepthAddress(), surface.pitch));
    surface.bits = half ? 16 : 32;
    surface.tile_mode = depth.z_info.tile_mode_index;
    DkImageFormat format = stencil ? DkImageFormat_ZF32_X24S8 : half ? DkImageFormat_Z16 : DkImageFormat_ZF32;
    if (stencil && half) return nullptr;
    u64 before = made;
    Image *image = find(depth.DepthAddress(), surface, format, true, false, WRITE).image;
    if (!image) return nullptr;
    if (stencil && !has_stencil(image->format)) {
        retire(image);
        image = find(depth.DepthAddress(), surface, format, true, false, WRITE).image;
    }
    if (made != before && surface.layers > 1) image->empty = registers.depth_clear, layers_empty(image);
    image->used = frame_number;
    if (stencil) stencil_place(image, depth.StencilAddress());
    return image;
}

bool image_shows(Image *screen, const u32 *words, DkImageFormat format) {
    if (!screen || !screen->is_screen || screen_needed || (finished.screen && finished.screen != screen)) return false;
    AmdGpu::Image about;
    memcpy(&about, words, 32);
    Image *image = image_of(words, false).image;
    bool plain = image && image->format == color_format(about.GetDataFmt(), about.GetNumberFmt()) && screen->format == format;
    if (!plain || image->surface.width != screen->surface.width || image->surface.height != screen->surface.height) return false;
    finished = {screen, {image, about.DstSelect().r == AmdGpu::CompSwizzle::Blue}, image->order};
    static bool told;
    if (!told) told = true, say("screen: the finished picture is shown itself, without the last copy of the game");
    return true;
}

Shown image_screen(const Screen *screen) {
    Image *newest = nullptr;
    clean();
    auto range = images.equal_range(screen->address);
    for (auto at = range.first; at != range.second; ++at)
        if (at->second->surface.pitch == screen->pitch && (!newest || at->second->order > newest->order)) newest = at->second;
    if (!newest) return {};
    newest->is_screen = true;
    image_read(newest);
    if (newest != finished.screen) return {newest, !(screen->format & 0x2200)};
    Shown shown = finished.shown;
    if (shown.image->order != finished.order) screen_wanted("is late, the next one is drawn already");
    finished = {};
    return shown;
}

void image_read(const Image *image) {
    if (image == moved.empty) move_back();
    if (image == loan.borrower && loan.state == Loaned::HELD) lend_back();
}

void image_used(Image *image) {
    if (image == moved.empty || image == moved.holder) move_back();
    if (image->is_depth) depth_written(image, Loaned::ALL), layers_forget(image);
}

void image_covered(const Image *image) {
    if (image == moved.empty) moved = {};
    loan.covered(image);
}

void depth_written(Image *image, u32 bits) {
    if (loan.written(image, bits, frame_number)) lend_back();
}

void image_touch(Image *image) {
    if (image == finished.screen) screen_wanted("is drawn over");
    if (image->checked != frame_number) image->checked = frame_number, image->print = fingerprint(image->address, image->bytes);
    image->on_gpu = true;
    image->stale = image->fresh = false;
    image->order = ++work_order;
    image->twin = image->filled = 0;
    u64 first = image->address >> 16, count = ((image->address + image->bytes - 1) >> 16) - first + 1, before = std::min(count, PAGES - first % PAGES);
    std::fill_n(touched + first % PAGES, before, work_order);
    std::fill_n(touched, count - before, work_order);
    for (u64 block = first / BLOCK; block <= (first + count - 1) / BLOCK; ++block) touched_blocks[block % (PAGES / BLOCK)] = work_order;
}

void image_answer(Image *image) {
    const Surface &surface = image->surface;
    if (!option(SET_ANSWER_PICTURES) || !surface_is_point(&surface) || !can_store(image)) return;
    DkGpuAddr to = guest_gpu(image->address, surface.bits / 8, true);
    if (to == DK_GPU_ADDR_INVALID) return;
    image_read(image);
    barrier_wanted();
    barrier_place();
    copy_out(image, 0, to);
    barrier_wanted();
    guest_written(image->address, surface.bits / 8);
    image->stale = false;
    image->stored = image->order;
    image->answered = batch_number;
    ++answers;
}

void images_flush(u64 at, u64 size) {
    leaving.finish(at, size);
    if (!touched_last(at, size)) return;
    std::vector<Image *> dirty;
    overlapping(at, size, [&](Image *image) {
        if (image->on_gpu && image->stored != image->order) dirty.push_back(image);
    });
    std::sort(dirty.begin(), dirty.end(), [](Image *a, Image *b) { return a->order < b->order; });
    for (Image *image : dirty) store(image, " is read as a buffer");
}

bool images_copy(u64 to, u64 from, u64 size) {
    if (size >= LEAST_STENCIL && stencil_copy(to, from)) return true;
    Image *source = nullptr;
    overlapping(from, size, [&](Image *image) {
        if (image->on_gpu && image->address == from && image->bytes <= size && (!source || image->order > source->order)) source = image;
    });
    if (!source || source->order < touched_last(from, source->bytes)) return false;
    source->used = frame_number;
    Image *target = find(to, source->surface, source->format, source->is_depth, true, WRITE).image;
    if (!target || target == source || target->format != source->format) return false;
    loan.read(source, Loaned::STENCIL, frame_number);
    image_covered(target), image_read(source), image_used(target);
    if (!lend_whole(source, target) && !move_whole(source, target)) copy_whole(source, target);
    target->used = frame_number;
    image_touch(target);
    target->twin = source->order;
    target->painted = source->painted;
    return true;
}

void meta_register(u64 at) { metas.try_emplace(at); }
bool meta_clear(u64 at, u64 size, u32 value) {
    bool found = false;
    for (auto it = metas.lower_bound(at); it != metas.end() && it->first < at + size; ++it)
        it->second = {value, ~0ull}, found = true;
    images_altered += found;
    return found;
}
void meta_copy(u64 to, u64 from, u64 size) {
    for (auto it = metas.lower_bound(to); it != metas.end() && it->first < to + size; ++it) {
        auto source = metas.find(from + (it->first - to));
        it->second = source == metas.end() ? Meta{} : source->second;
        ++images_altered;
    }
}
bool meta_take(u64 at, u32 slice) {
    auto meta = metas.find(at);
    if (meta == metas.end() || !(meta->second.clean_slices >> (slice & 63) & 1)) return false;
    meta->second.clean_slices &= ~(1ull << (slice & 63));
    return true;
}
u64 meta_waiting(u64 at, u32 slices) {
    auto meta = metas.find(at);
    return meta == metas.end() ? 0 : meta->second.clean_slices & (slices < 64 ? (1ull << slices) - 1 : ~0ull);
}

u32 sampler_of(const u32 *words, bool compare, bool sharp) {
    static u64 asked = ~0ull;
    static float most;
    if (asked != frame_number) asked = frame_number, most = std::max(1.0f, (float)option(SET_ANISOTROPY));
    u64 key = (((words[0] * 0x9E3779B97F4A7C15ull ^ words[1]) * 0x9E3779B97F4A7C15ull ^ words[2]) * 0x9E3779B97F4A7C15ull ^ words[3]) * 0x9E3779B97F4A7C15ull ^ (u64)(sharp ? most : 1) ^ (u64)compare << 63;
    auto &near = near_samplers[key >> 32 & (NEAR_SAMPLERS - 1)];
    if (key_did(SET_SHORT_LOOKS, ways.looks && near.id && near.key == key)) return near.id;
    auto [at, fresh] = samplers.try_emplace(key);
    if (!fresh) return near = {key, at->second}, at->second;
    gcn_sampler_desc about;
    gcn_decode_sampler(words, &about);
    static const DkWrapMode modes[8] = {DkWrapMode_Repeat, DkWrapMode_MirroredRepeat, DkWrapMode_ClampToEdge, DkWrapMode_MirrorClampToEdge,
                                        DkWrapMode_Clamp, DkWrapMode_MirrorClamp, DkWrapMode_ClampToBorder, DkWrapMode_MirrorClampToBorder};
    DkSampler made;
    dkSamplerDefaults(&made);
    made.wrapMode[0] = modes[about.clamp_x & 7];
    made.wrapMode[1] = modes[about.clamp_y & 7];
    made.wrapMode[2] = modes[about.clamp_z & 7];
    made.magFilter = about.xy_mag_filter & 1 ? DkFilter_Linear : DkFilter_Nearest;
    made.minFilter = about.xy_min_filter & 1 ? DkFilter_Linear : DkFilter_Nearest;
    made.mipFilter = about.mip_filter == 2 ? DkMipFilter_Linear : about.mip_filter == 1 ? DkMipFilter_Nearest : DkMipFilter_None;
    made.maxAnisotropy = sharp && about.xy_min_filter >= 2 ? std::min(most, (float)(1u << std::min<u32>(about.max_aniso, 4))) : 1.0f;
    made.lodClampMin = about.min_lod;
    made.lodClampMax = std::max(about.max_lod, about.min_lod);
    made.lodBias = about.lod_bias;
    float edge = about.border_color_type == 2 ? 1.0f : 0.0f;
    for (u32 k = 0; k < 4; ++k) made.borderColor[k].value_f = k == 3 && about.border_color_type ? 1.0f : edge;
    made.compareEnable = compare;
    made.compareOp = (DkCompareOp)(about.depth_compare_func + 1);
    return at->second = descriptor_sampler(made);
}

void render_reload(u64 at, u64 size) { images_written(at, size); }

void images_written(u64 at, u64 size) {
    leaving.written(at, size);
    overlapping(at, size, [&](Image *image) {
        image->filled = 0;
        u64 start = std::max(at, image->address), end = std::min(at + size, image->address + image->bytes);
        if (!image->on_gpu || (end - start) * 8 >= image->bytes) image->stale = true;
        else image->crossed = batch_number, image->crossed_after = work_order;
    });
}

void images_filled(u64 at, u64 size, u32 value) {
    overlapping(at, size, [&](Image *image) {
        u32 bits = image->surface.bits;
        bool even = bits >= 32 || (value >> 16 == (value & 0xFFFF) && (bits == 16 || (value >> 8 & 0xFF) == (value & 0xFF)));
        if (even && image->stale && !image->is_depth && at <= image->address && at + size >= image->address + image->bytes) image->filled = work_order, image->fill = value;
    });
}

static void squeezed_print(void) {
    u32 count = 0, targets = 0;
    u64 bytes = 0;
    for (auto &[at, image] : images) targets += image->is_target, count += image->squeezed, bytes += image->squeezed ? image->room.size : 0;
    say("compressed targets: %u of %u, %llu MB, %zu left alone because shaders write to them", count, targets, bytes >> 20, loose.size());
}

void images_scene(void) {
    scene_began = frame_number;
    cleaned = frame_number + LEFT_FRAMES - CLEAN_FRAMES;
}

void images_spare(void) {
    std::vector<Image *> idle;
    for (auto &[at, image] : images) {
        bool thrown_away = image->is_target && image->used < scene_began;
        if ((!image->on_gpu || thrown_away) && image->used + 1 < frame_number && !paints_on(image)) idle.push_back(image);
    }
    auto kept = std::partition(idle.begin(), idle.end(), [](const Image *image) { return !unsaved(image); });
    std::for_each(idle.begin(), kept, retire);
    std::for_each(kept, idle.end(), [](Image *image) { store(image, " leaves"), retire(image); });
}

static void spared_print(void) {
    double frames = (double)(frame_number - spared_since);
    for (const auto &[text, count] : spared) say("  image writebacks left out: %.2f a frame (%s)", count / frames, text.c_str());
    if (needed) say("  image writebacks left out and needed after all: %llu", needed);
    spared.clear();
    spared_since = frame_number;
}

void images_print(void) {
    if (squeezing()) squeezed_print();
    if (checks_pictures()) say("pictures checked: %llu, %llu differed from the memory of the game", pictures_checked, pictures_differ);
    if (mends_pictures()) say("small levels checked: %llu, %llu spoiled and loaded again, %llu changed by the game and loaded again", small_checked, small_spoiled, small_changed);
    layers_print();
    say("copies: %llu pictures handed over instead, %llu of them copied back, %llu depths lent, %llu of them copied after all, %llu read too late", swaps, returns, loan.given, loan.returned, loan.missed);
    say("images: %zu alive of %llu made, %llu MB of game memory, %llu loads, %llu left out before a clear, %llu written back, %llu depths made again for their readers, %llu later, %llu of those in a hurry, %llu given up, %llu of one pixel given to the game", images.size(), made, bytes_total >> 20, loads, restarts, stores, depths_resized, leaving.laid, leaving.hurried, leaving.thrown, answers);
    if (cubes_torn) say("  a cube without six square faces was read as black %llu times, the last one at %llx", cubes_torn, cube_torn);
    std::vector<std::pair<u32, std::string>> list;
    for (const auto &[text, count] : writebacks) list.push_back({count, text});
    std::sort(list.rbegin(), list.rend());
    for (size_t k = 0; k < list.size() && k < SHOWN; ++k) say("  synchronous image writebacks: %u (%s)", list[k].first, list[k].second.c_str());
    writebacks.clear();
    spared_print();
}
