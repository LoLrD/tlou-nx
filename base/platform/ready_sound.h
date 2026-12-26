#pragma once

#include <stdint.h>
#include <string.h>

#define READY_MARK "SNDREADY"
#define READY_NAME "ready-sounds.bin"

enum { READY_VERSION = 1, READY_LANES = 8, READY_STEPS = 32, READY_SAMPLES = 1024, READY_FRAMES = 4, READY_FILTERS = 16, READY_BITS = 12, READY_BLOCK = READY_LANES + READY_STEPS * READY_LANES / 2 };

typedef struct {
    char mark[8];
    uint32_t version, sounds, anchors, spare;
    uint64_t list, sum;
} ReadyHead;

typedef struct {
    uint64_t at;
    uint32_t pieces, piece_size, config;
    uint16_t size, channels;
} ReadySound;

typedef struct {
    uint64_t print;
    uint32_t sound, piece;
} ReadyAnchor;

typedef struct {
    uint32_t print, sum;
    uint16_t used[READY_FRAMES];
    int16_t before[2][READY_LANES];
} ReadyPiece;

static const int16_t ready_filters[2][READY_FILTERS] = {
    {0, 713, 1841, 2318, 3079, 3294, 4018, 4243, 4956, 5662, 6757, 6869, 7890, 7933, 7996, 8070},
    {0, -2316, -3726, -2583, -1462, -3524, -3011, -339, -2904, -2725, -2829, -3379, -3833, -4007, -3940, -4014},
};

static inline uint64_t ready_mix(uint64_t print, const void *data, uint32_t size) {
    const uint8_t *at = (const uint8_t *)data;
    for (uint32_t k = 0; k + 8 <= size; k += 8) {
        uint64_t word;
        memcpy(&word, at + k, sizeof word);
        print = (print ^ word) * 0x9E3779B97F4A7C15ull;
        print ^= print >> 29;
    }
    return print;
}

static inline uint32_t ready_blocks(uint32_t channels) { return READY_SAMPLES * channels / (READY_LANES * READY_STEPS); }
static inline uint32_t ready_piece_size(uint32_t channels) { return (uint32_t)sizeof(ReadyPiece) + ready_blocks(channels) * READY_BLOCK; }
