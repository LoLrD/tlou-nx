#pragma once

#include <stdint.h>

#define PACKED_MARK "RXLZ4BLK"
#define PACKED_END "RXLZ4END"
#define PACKED_SUFFIX ".lz4b"

enum { PACKED_LZ4 = 1, PACKED_ZXC = 2 };

typedef struct {
    char mark[8];
    uint32_t version, block;
    uint64_t size;
    uint32_t count, zero;
} PackedHead;

typedef struct {
    uint64_t index_at;
    char mark[8];
} PackedFoot;
