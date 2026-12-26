#include "ready.h"

#include "ready_sound.h"

#include <arm_neon.h>
#include <stdio.h>
#include <stdlib.h>

enum { PLACES = 16, CHUNK_SIZE = 128 << 10, HALVES = 2, STACK = 64 << 10, SOUNDS_MOST = 1 << 16, ANCHORS_MOST = 1 << 20, PACKED_MOST = 2048, SHELF_BITS = 12, SHELVES = 1 << SHELF_BITS };

typedef struct {
    u8 *data;
    u64 wanted, have;
} Half;

struct Ready {
    const ReadySound *sound;
    u32 piece;
    bool started, joined;
    Half halves[HALVES];
    Heard *heard;
};

static Ready places[PLACES];
static ReadySound *sounds;
static ReadyAnchor *anchors;
static u32 shelves[SHELVES + 1];
static ReadyHead head;
static u32 bell;
static bool broken;
static u64 taken, late, starting, damaged, bytes_read;

static bool list_read(u64 size) {
    u64 sounds_size = head.sounds * sizeof *sounds, anchors_size = head.anchors * sizeof *anchors;
    if (head.sounds > SOUNDS_MOST || head.anchors > ANCHORS_MOST || head.list + sounds_size + anchors_size != size) return false;
    sounds = malloc(sounds_size);
    anchors = malloc(anchors_size);
    bool whole = host_aside_read(sounds, sounds_size, (i64)head.list) == (i64)sounds_size && host_aside_read(anchors, anchors_size, (i64)(head.list + sounds_size)) == (i64)anchors_size;
    return whole && ready_mix(ready_mix(0, sounds, (u32)sounds_size), anchors, (u32)anchors_size) == head.sum;
}

static bool list_fits(void) {
    for (u32 k = 0; k < head.sounds; ++k) {
        const ReadySound *sound = &sounds[k];
        bool known = sound->channels == 1 || sound->channels == 2 || sound->channels == 4;
        if (!known || sound->size > PACKED_MOST || sound->piece_size != ready_piece_size(sound->channels) || sound->at + (u64)sound->pieces * sound->piece_size > head.list) return false;
    }
    for (u32 k = 0; k < head.anchors; ++k)
        if (anchors[k].sound >= head.sounds || anchors[k].piece >= sounds[anchors[k].sound].pieces) return false;
    return true;
}

static const char *file_problem(const char *path) {
    i64 size = host_aside_open(path);
    if (size < 0) return "there is no such file";
    if (host_aside_read(&head, sizeof head, 0) != sizeof head || memcmp(head.mark, READY_MARK, sizeof head.mark)) return "it is another file";
    if (head.version != READY_VERSION) return "it was made for another version of the port";
    return list_read((u64)size) && list_fits() ? NULL : "it is damaged or cut";
}

static u32 chunk_pieces(const ReadySound *sound) { return CHUNK_SIZE / sound->piece_size; }
static u64 chunk_name(const ReadySound *sound, u32 chunk) { return (u64)(sound - sounds + 1) << 32 | chunk; }

static void chunk_read(Half *half, u64 name) {
    const ReadySound *sound = &sounds[(name >> 32) - 1];
    u32 first = (u32)name * chunk_pieces(sound), count = sound->pieces - first < chunk_pieces(sound) ? sound->pieces - first : chunk_pieces(sound);
    __atomic_store_n(&half->have, 0, __ATOMIC_SEQ_CST);
    i64 size = (i64)count * sound->piece_size;
    if (host_aside_read(half->data, (u64)size, (i64)(sound->at + (u64)first * sound->piece_size)) != size) {
        if (!__atomic_exchange_n(&broken, true, __ATOMIC_ACQ_REL)) say("ready sounds: the card did not give them, every sound is decoded as before");
        return;
    }
    __atomic_fetch_add(&bytes_read, (u64)size, __ATOMIC_RELAXED);
    __atomic_store_n(&half->have, name, __ATOMIC_RELEASE);
}

static bool chunks_look(void) {
    bool any = false;
    for (u32 k = 0; k < PLACES * HALVES && !__atomic_load_n(&broken, __ATOMIC_ACQUIRE); ++k) {
        Half *half = &places[k / HALVES].halves[k % HALVES];
        u64 name = __atomic_load_n(&half->wanted, __ATOMIC_ACQUIRE);
        if (!name || name == __atomic_load_n(&half->have, __ATOMIC_ACQUIRE)) continue;
        chunk_read(half, name);
        any = true;
    }
    return any;
}

static void read_ahead(void *unused) {
    host_aside_last();
    for (;;) {
        u32 seen = __atomic_load_n(&bell, __ATOMIC_ACQUIRE);
        if (!chunks_look()) host_wait(&bell, seen, HOST_FOREVER);
    }
}

static void shelves_fill(void) {
    for (u32 k = 0; k < head.anchors; ++k) ++shelves[(anchors[k].print >> (64 - SHELF_BITS)) + 1];
    for (u32 k = 0; k < SHELVES; ++k) shelves[k + 1] += shelves[k];
}

static void places_make(void) {
    u64 heard_size = sizeof(Heard) + 2 * PACKED_MOST + READY_SAMPLES * 4 * sizeof(i16);
    for (u32 k = 0; k < PLACES; ++k) {
        for (u32 half = 0; half < HALVES; ++half) places[k].halves[half].data = malloc(CHUNK_SIZE);
        places[k].heard = aligned_alloc(16, (heard_size + 15) & ~15ull);
    }
}

static bool opened(void) {
    static bool tried, there;
    if (tried) return there;
    tried = true;
    if (!option(SET_READY_SOUNDS)) return false;
    char path[1024];
    snprintf(path, sizeof path, "%s/" READY_NAME, host_data_folder());
    const char *problem = file_problem(path);
    if (problem) {
        say("ready sounds: %s is not used, every sound is decoded as before: %s", path, problem);
        return false;
    }
    shelves_fill();
    places_make();
    there = host_thread_start(read_ahead, NULL, STACK, "ready sounds", HOST_PRIORITY_WORKER, HOST_ANY_CORE);
    say("ready sounds: %u in the background come from the card, %llu MB", head.sounds, head.list >> 20);
    return there;
}

static const ReadyAnchor *anchor_of(u64 print) {
    u32 shelf = (u32)(print >> (64 - SHELF_BITS));
    for (u32 k = shelves[shelf]; k < shelves[shelf + 1]; ++k)
        if (anchors[k].print == print) return &anchors[k];
    return NULL;
}

static void chunk_want(Ready *place, u32 chunk) {
    if (chunk * chunk_pieces(place->sound) >= place->sound->pieces) return;
    Half *half = &place->halves[chunk % HALVES];
    u64 name = chunk_name(place->sound, chunk);
    if (__atomic_load_n(&half->wanted, __ATOMIC_RELAXED) == name) return;
    __atomic_store_n(&half->wanted, name, __ATOMIC_RELEASE);
    __atomic_fetch_add(&bell, 1, __ATOMIC_RELEASE);
    host_wake(&bell, false);
}

static bool place_take(Ready **own, const ReadyAnchor *anchor) {
    for (u32 k = 0; k < PLACES && !*own; ++k)
        if (!places[k].sound) *own = &places[k];
    if (!*own) return false;
    (*own)->sound = &sounds[anchor->sound];
    (*own)->piece = anchor->piece;
    (*own)->started = (*own)->joined = false;
    return true;
}

void ready_leave(Ready **own) {
    Ready *place = *own;
    if (!place) return;
    for (u32 k = 0; k < HALVES; ++k) __atomic_store_n(&place->halves[k].wanted, 0, __ATOMIC_RELEASE);
    place->sound = NULL;
    *own = NULL;
}

static const ReadyPiece *piece_of(const Ready *place) {
    u32 many = chunk_pieces(place->sound), chunk = place->piece / many;
    const Half *half = &place->halves[chunk % HALVES];
    if (__atomic_load_n(&half->have, __ATOMIC_ACQUIRE) != chunk_name(place->sound, chunk)) return NULL;
    return (const ReadyPiece *)(half->data + place->piece % many * place->sound->piece_size);
}

static bool follow(Ready **own, u64 print, u32 size, u32 config) {
    Ready *place = *own;
    if (place && ++place->piece < place->sound->pieces && size == place->sound->size) {
        const ReadyPiece *piece = piece_of(place);
        if (!piece || piece->print == print >> 32) return place->joined = true;
    }
    const ReadyAnchor *anchor = anchor_of(print);
    if (anchor && sounds[anchor->sound].size == size && sounds[anchor->sound].config == config && place_take(own, anchor)) return true;
    ready_leave(own);
    return false;
}

typedef struct {
    int16x8_t first, second, scale, one, two;
} Lanes;

static inline int16x8_t lanes_step(Lanes *lanes, int16x8_t code) {
    int32x4_t low = vmlal_s16(vmull_s16(vget_low_s16(code), vget_low_s16(lanes->scale)), vget_low_s16(lanes->second), vget_low_s16(lanes->two));
    int32x4_t high = vmlal_high_s16(vmull_high_s16(code, lanes->scale), lanes->second, lanes->two);
    low = vmlal_s16(low, vget_low_s16(lanes->first), vget_low_s16(lanes->one));
    high = vmlal_high_s16(high, lanes->first, lanes->one);
    lanes->second = lanes->first;
    return lanes->first = vqrshrn_high_n_s32(vqrshrn_n_s32(low, READY_BITS), high, READY_BITS);
}

static inline void lanes_write(i16 *to, u32 channels, u32 steps, int16x8_t value) {
    if (channels == 4) {
        vst1_s16(to, vget_low_s16(value));
        vst1_s16(to + 4 * steps, vget_high_s16(value));
    } else if (channels == 2) {
        int32x4_t pairs = vreinterpretq_s32_s16(value);
        vst1q_lane_s32((int32_t *)to, pairs, 0);
        vst1q_lane_s32((int32_t *)(to + 2 * steps), pairs, 1);
        vst1q_lane_s32((int32_t *)(to + 4 * steps), pairs, 2);
        vst1q_lane_s32((int32_t *)(to + 6 * steps), pairs, 3);
    } else {
        i16 one[READY_LANES];
        vst1q_s16(one, value);
        for (u32 lane = 0; lane < READY_LANES; ++lane) to[lane * steps] = one[lane];
    }
}

static void lanes_about(Lanes *lanes, const u8 *about) {
    i16 one[READY_LANES], two[READY_LANES];
    for (u32 lane = 0; lane < READY_LANES; ++lane) one[lane] = ready_filters[0][about[lane] >> 4], two[lane] = ready_filters[1][about[lane] >> 4];
    lanes->one = vld1q_s16(one);
    lanes->two = vld1q_s16(two);
    lanes->scale = vshlq_s16(vdupq_n_s16(1), vreinterpretq_s16_u16(vmovl_u8(vand_u8(vld1_u8(about), vdup_n_u8(15)))));
}

static inline void lanes_unpack(const ReadyPiece *piece, u32 channels, i16 *out) {
    const u8 *at = (const u8 *)(piece + 1);
    const uint8x16_t none = vdupq_n_u8(0);
    u32 steps = READY_SAMPLES * channels / READY_LANES;
    Lanes lanes = {.first = vld1q_s16(piece->before[0]), .second = vld1q_s16(piece->before[1])};
    for (u32 k = 0; k < steps;) {
        lanes_about(&lanes, at);
        at += READY_LANES;
        for (u32 end = k + READY_STEPS; k < end; k += 4, at += 16) {
            uint8x16_t bytes = vld1q_u8(at), even = vshlq_n_u8(bytes, 4), odd = vandq_u8(bytes, vdupq_n_u8(0xF0));
            uint8x16_t codes[2] = {vzip1q_u8(even, odd), vzip2q_u8(even, odd)};
            for (u32 half = 0; half < 2; ++half) {
                lanes_write(out + (k + 2 * half) * channels, channels, steps, lanes_step(&lanes, vreinterpretq_s16_u8(vzip1q_u8(none, codes[half]))));
                lanes_write(out + (k + 2 * half + 1) * channels, channels, steps, lanes_step(&lanes, vreinterpretq_s16_u8(vzip2q_u8(none, codes[half]))));
            }
        }
    }
}

static void piece_unpack(const ReadyPiece *piece, u32 channels, i16 *out) {
    if (channels == 4) lanes_unpack(piece, 4, out);
    else if (channels == 2) lanes_unpack(piece, 2, out);
    else lanes_unpack(piece, 1, out);
}

static bool piece_copy(const ReadyPiece *from, u32 size, u64 print, ReadyPiece *to) {
    memcpy(to, from, size);
    if (to->print == print >> 32 && to->sum == ready_mix(0, to->used, size - (u32)offsetof(ReadyPiece, used)) >> 32) return true;
    if (!damaged++) say("ready sounds: a piece is damaged, it is decoded as before");
    return false;
}

static Heard *piece_give(Ready *place, const HeardKey *key, const ReadyPiece *piece) {
    Heard *heard = place->heard;
    u32 channels = place->sound->channels;
    *heard = (Heard){.size = key->size, .sound_size = READY_SAMPLES * channels * 2, .users = 1, .config = key->config, .fresh = !key->before};
    for (u32 k = 0; k < READY_FRAMES; ++k) heard->used[k] = piece->used[k];
    if (key->before) memcpy(heard->data, key->before, key->size);
    memcpy(heard->data + key->size, key->now, key->size);
    piece_unpack(piece, channels, heard_sound(heard));
    return heard;
}

Heard *ready_find(Ready **own, const HeardKey *key) {
    if (!opened() || __atomic_load_n(&broken, __ATOMIC_ACQUIRE)) return ready_leave(own), NULL;
    u64 print = ready_mix(key->config, key->now, key->size);
    if (!follow(own, print, key->size, key->config)) return NULL;
    Ready *place = *own;
    u32 chunk = place->piece / chunk_pieces(place->sound);
    chunk_want(place, chunk);
    chunk_want(place, chunk + 1);
    const ReadyPiece *piece = piece_of(place);
    if (!piece) return ++*(place->started ? &late : &starting), NULL;
    place->started = true;
    bool joins = place->piece ? place->joined && key->before : !key->before;
    _Alignas(16) u8 room[sizeof(ReadyPiece) + READY_SAMPLES * 4 / (READY_LANES * READY_STEPS) * READY_BLOCK];
    ReadyPiece *own_piece = (ReadyPiece *)room;
    if (!joins || !piece_copy(piece, place->sound->piece_size, print, own_piece)) return ++starting, NULL;
    ++taken;
    return piece_give(place, key, own_piece);
}

void ready_print(void) {
    if (!taken && !late && !starting) return;
    say("ready sounds: %llu pieces from the card, %llu late, %llu decoded while a sound starts, %llu damaged; %.1f MB read", taken, late, starting, damaged, (double)__atomic_load_n(&bytes_read, __ATOMIC_RELAXED) / 1048576);
}
