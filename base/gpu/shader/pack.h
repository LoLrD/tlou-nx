#pragma once

#include "../pm4/numbers.h"

enum { PACK_MARK = 0x4B415053, PACK_TEXTURES = 32, PACK_STORAGE = 8, PACK_BUFFERS = 32, PACK_BOUND = 16, PACK_REST = 1, PACK_FLAT = 2, PACK_SCRATCH = 32768, PACK_POINTER = 0xFFFF };

typedef struct {
    u32 mark, entry_size;
    u64 count, data_at;
} PackHead;

typedef struct {
    u64 hash, whole, blob_at, code_at, fast_at;
    u32 stage, variant, blob_size, code_size, fast_size, split, wide, push, flat, words, idle, table_slot, table_from, table_words, rated, texture_count, storage_count, buffer_count;
    u16 textures[PACK_TEXTURES][2], storage[PACK_STORAGE], buffers[PACK_BUFFERS], constants[PACK_BUFFERS][2];
} PackEntry;
