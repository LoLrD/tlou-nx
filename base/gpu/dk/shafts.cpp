#include "shafts.h"

#include "../../menu/panel.h"
#include "../../platform/host.h"
#include "../../platform/settings.h"
#include "../shader/sharps.h"
#include "../stretch/generated/kept.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace {

enum { FIRST, DRAWN, SECOND, LINES, SHADOW, DEPTH, PARTS };
enum { LIGHT_ROW = 3, STEP_ROW = 6, KIND_ROW = 8, ROWS_KEPT = 1152, LAYERS = 32 };
constexpr u64 COUNTED[2] = {0x05866787, 0xBB1D430E}, PAINTED = 0xAD16E118;
constexpr u32 SIDE = 512, LINE_ROWS = 4, HEAD = 16, ALIGN = 256, GROUP = 16, PACKED = 0, REST_FRAMES = 6, ANY_SHAFT = 10, GOOD_WANTED = 1;
constexpr u32 ROW_STEP = 2, COLUMN_STEP = 16, BRIGHT_MOST = 100, CHANGED_MOST = 16;
constexpr float BRIGHT = 0.5f, CHANGED = 0.02f;

struct Part {
    u32 at, width, height, parts;

    u32 words(void) const { return parts ? width * height * parts : width / 2 * height; }
};

struct Rows {
    u64 frame;
    u8 bytes[ROWS_KEPT];
} counted[LAYERS];

struct Case {
    ShaftAgain again;
    Part parts[PARTS];
    u8 rows[2][ROWS_KEPT];
    u64 batch, frame;
    u32 layer;
    bool open, drawn, twice;
} now;

struct Verdict {
    u32 bright[3], changed[2], first, last;
    bool apart;

    bool bad(void) const { return bright[FIRST] > BRIGHT_MOST || bright[DRAWN] > BRIGHT_MOST || changed[0] > CHANGED_MOST || changed[1] > CHANGED_MOST || apart; }
};

const DkShader *shader;
Block room;
u32 room_size, wanted, bad_kept, good_kept, apart_told, writing, looked;
u64 rests_until;
char file_name[64];

const u8 *rows_of(const Stage &stage) {
    BufferRange about;
    return buffer_range(stage, 0, &about) && about.size >= ROWS_KEPT ? (const u8 *)about.at : nullptr;
}

bool looks_at_source(const u8 *bytes) {
    const float *rows = (const float *)bytes;
    u32 lines;
    memcpy(&lines, rows + 4 * KIND_ROW, 4);
    bool inside = fabsf(fabsf(rows[4 * STEP_ROW]) * (float)lines - (float)M_PI) < 0.01f;
    return wanted >= ANY_SHAFT || (rows[4 * LIGHT_ROW + 2] < 0 && rows[4 * KIND_ROW + 3] == 1 && inside);
}

struct Source {
    Image *image;
    u32 layer;
};

std::vector<Source> sources(const Stage &stage, const Bound &bound, bool written) {
    std::vector<Source> found;
    const std::vector<Image *> &images = written ? bound.written : bound.sampled;
    for (u32 k = 0; k < stage.shader->images.size() && found.size() < images.size(); ++k) {
        u32 words[8];
        if ((bool)stage.shader->images[k].is_storage != written || !image_words(stage, k, words)) continue;
        AmdGpu::Image about;
        memcpy(&about, words, 32);
        found.push_back({images[found.size()], (u32)about.base_array});
    }
    return found;
}

void part_keep(const Part &part, const Source &from) {
    u32 *head = (u32 *)(room.cpu + part.at);
    head[0] = part.width, head[1] = part.height, head[2] = part.parts, head[3] = from.layer;
    barrier_wanted();
    barrier_place();
    DkResHandle picture = dkMakeTextureHandle(image_layer(from.image, from.layer), 0);
    DkBufExtents to = {room.gpu + part.at, HEAD + part.words() * 4};
    u32 x = ((part.parts ? part.width : part.width / 2) + GROUP - 1) / GROUP, y = (part.height + GROUP - 1) / GROUP;
    put([=](DkCmdBuf list) {
        dkCmdBufBindShaders(list, DkStageFlag_Compute, &shader, 1);
        dkCmdBufBindTextures(list, DkStage_Compute, 0, &picture, 1);
        dkCmdBufBindStorageBuffers(list, DkStage_Compute, 0, &to, 1);
        dkCmdBufDispatchCompute(list, x, y, 1);
    }, call_add({.kind = CALL_PICTURE, .width = part.width, .height = part.height}));
    barrier_wanted();
}

bool room_ready(const Surface &shadow, const Surface &depth) {
    u32 at = 0;
    auto part = [&](u32 width, u32 height, u32 parts) {
        Part one = {at, width, height, parts};
        at = (at + HEAD + one.words() * 4 + ALIGN - 1) & ~(ALIGN - 1);
        return one;
    };
    for (u32 k = FIRST; k <= SECOND; ++k) now.parts[k] = part(SIDE, SIDE, 1);
    now.parts[LINES] = part(SIDE, LINE_ROWS, 4), now.parts[SHADOW] = part(shadow.width, shadow.height, PACKED), now.parts[DEPTH] = part(depth.width, depth.height, 1);
    if (room.memory && room_size == at) return true;
    if (room.memory) memory_return(room), room = {};
    if (!memory_lend(at, &room)) return progress_note("light: no room in memory yet"), say("shaft: no room for %u KB", at >> 10), false;
    if (!shader) shader = code_own(kept_code, sizeof kept_code);
    room_size = at;
    return true;
}

float light_at(u32 part, u32 row, u32 column) { return ((const float *)(room.cpu + now.parts[part].at + HEAD))[row * SIDE + column]; }

Verdict judge(void) {
    Verdict found = {.first = SIDE};
    constexpr float COLUMNS = SIDE / COLUMN_STEP;
    for (u32 row = 0; row < SIDE; row += ROW_STEP) {
        float sums[3] = {}, apart[2] = {};
        for (u32 column = COLUMN_STEP / 2; column < SIDE; column += COLUMN_STEP) {
            float light[3] = {light_at(FIRST, row, column), light_at(DRAWN, row, column), light_at(SECOND, row, column)};
            for (u32 k = 0; k < 3; ++k) sums[k] += light[k];
            for (u32 k = 0; k < 2; ++k) apart[k] += fabsf(light[k + 1] - light[0]);
        }
        for (u32 k = 0; k < 3; ++k) found.bright[k] += ROW_STEP * (sums[k] > BRIGHT * COLUMNS);
        for (u32 k = 0; k < 2; ++k) found.changed[k] += ROW_STEP * !(apart[k] <= CHANGED * COLUMNS);
        if (sums[DRAWN] > BRIGHT * COLUMNS) found.first = std::min(found.first, row), found.last = row;
    }
    found.apart = memcmp(now.rows[0], now.rows[1], ROWS_KEPT) != 0;
    return found;
}

void files_write(void *) {
    char path[512];
    snprintf(path, sizeof path, "%s", host_settings_file());
    char *name = strrchr(path, '/') + 1;
    snprintf(name, sizeof path - (size_t)(name - path), "%s", file_name);
    FILE *file = fopen(path, "wb");
    if (file) {
        fwrite(now.rows, 1, sizeof now.rows, file);
        for (const Part &part : now.parts) fwrite(room.cpu + part.at, 4, HEAD / 4 + part.words(), file);
        fclose(file);
    }
    say(file ? "shaft: %s is on the card" : "shaft: %s was not written", file_name);
    __atomic_store_n(&writing, 0, __ATOMIC_RELEASE);
}

void note(void) {
    char text[96];
    bool done = bad_kept >= wanted % ANY_SHAFT && good_kept >= GOOD_WANTED;
    snprintf(text, sizeof text, done ? "light: done, close the game" : "light: %u of %u bad, %u of %u good, looked %u times", bad_kept, wanted % ANY_SHAFT, good_kept, GOOD_WANTED, looked);
    progress_note(text);
}

void finish(void) {
    Verdict found = judge();
    bool bad = found.bad(), keeps = bad ? bad_kept < wanted % ANY_SHAFT : good_kept < GOOD_WANTED;
    ++looked;
    if (bad || keeps)
        say("shaft %s, frame %llu, layer %u: bright rows %u, before the drawing %u from %u to %u, counted again %u; rows that changed before the drawing %u, after a full wait %u; constants of the drawing %s", bad ? "BAD" : "good",
            now.frame, now.layer, found.bright[FIRST], found.bright[DRAWN], found.first, found.last, found.bright[SECOND], found.changed[0], found.changed[1], found.apart ? "ANOTHER SHAFT" : "the same");
    if (keeps) {
        snprintf(file_name, sizeof file_name, "shaft-%s-%u.bin", bad ? "bad" : "good", bad ? ++bad_kept : ++good_kept);
        __atomic_store_n(&writing, 1, __ATOMIC_RELEASE);
        if (!host_thread_start(files_write, nullptr, 64 << 10, "shaft files", HOST_PRIORITY_WORKER, HOST_ANY_CORE)) files_write(nullptr);
    }
    note();
}

}

void shaft_counted(const Stage &stage, const Bound &bound, const u32 *groups) {
    static const u32 asked = (u32)option(SET_SHAFT_DUMPS);
    wanted = asked;
    u64 hash = stage.shader->info.pgm_hash;
    if (!wanted || !groups || (hash != COUNTED[0] && hash != COUNTED[1])) return;
    const u8 *rows = rows_of(stage);
    std::vector<Source> read = sources(stage, bound, false), written = sources(stage, bound, true);
    if (!rows || read.size() != 3 || written.empty() || written.back().layer >= LAYERS) return;
    Source light = written.back();
    memcpy(counted[light.layer].bytes, rows, ROWS_KEPT), counted[light.layer].frame = frame_number;
    bool full = bad_kept >= wanted % ANY_SHAFT && good_kept >= GOOD_WANTED;
    if (now.open || now.batch || full || __atomic_load_n(&writing, __ATOMIC_ACQUIRE) || frame_number < rests_until || !looks_at_source(rows)) return;
    if (!room_ready(read[1].image->surface, read[2].image->surface)) return void(rests_until = frame_number + 60);
    now.again.stage = stage, now.again.bound = bound;
    memcpy(now.again.groups, groups, sizeof now.again.groups);
    memcpy(now.rows[0], rows, ROWS_KEPT);
    now.layer = light.layer, now.frame = frame_number, now.open = true, now.drawn = now.twice = false;
    part_keep(now.parts[FIRST], light);
}

void shaft_before_draw(const Stage &stage, const Bound &bound) {
    if (!wanted || !stage.shader || stage.shader->info.pgm_hash != PAINTED) return;
    const u8 *rows = rows_of(stage);
    std::vector<Source> read = sources(stage, bound, false);
    if (!rows || read.size() != 3 || read[2].layer >= LAYERS) return;
    const Rows &made = counted[read[2].layer];
    bool apart = made.frame != frame_number || memcmp(made.bytes, rows, ROWS_KEPT);
    if (apart && apart_told++ < 40) say("shaft: frame %llu draws from layer %u of the light, it was counted %s", frame_number, read[2].layer, made.frame != frame_number ? "in another frame" : "for another shaft");
    if (!now.open || now.drawn || read[2].layer != now.layer) return;
    memcpy(now.rows[1], rows, ROWS_KEPT);
    part_keep(now.parts[DRAWN], read[2]);
    now.drawn = true;
}

const ShaftAgain *shaft_after_draw(void) {
    if (!now.open || !now.drawn || now.twice) return nullptr;
    now.twice = true;
    barrier_wanted();
    return &now.again;
}

void shaft_counted_again(void) {
    std::vector<Source> read = sources(now.again.stage, now.again.bound, false), written = sources(now.again.stage, now.again.bound, true);
    part_keep(now.parts[SECOND], written.back());
    for (u32 k = 0; k < 3; ++k) part_keep(now.parts[LINES + k], read[k]);
    now.batch = batch_number, now.open = false;
}

void shaft_frame(void) {
    if (!wanted) return;
    if (now.open) now.open = false, rests_until = frame_number + REST_FRAMES;
    if (!now.batch || batch_done() < now.batch) return;
    now.batch = 0, rests_until = frame_number + REST_FRAMES;
    finish();
}
