#pragma once

#include <string.h>

#include "../pm4/numbers.h"
#include "gcn_recompiler.h"

static inline gcn_sw_stage catalog_stage(gcn_hw_stage stage) { return stage == GCN_HW_CS ? GCN_SW_COMPUTE : stage == GCN_HW_PS ? GCN_SW_FRAGMENT : GCN_SW_VERTEX; }

static inline u64 catalog_hash(u64 code, bool (*present)(u64 at, u64 size)) {
    const u32 *words = (const u32 *)code;
    if (words[0] == 0xBEEB03FF) {
        const u8 *footer = (const u8 *)(words + (words[1] + 1) * 2);
        if (present((u64)footer, 32) && !memcmp(footer, "OrbShdr", 7)) return *(const u64 *)(footer + 16);
    }
    u64 hash = 0xCBF29CE484222325ull;
    for (u32 k = 0; k < 64; ++k) hash = (hash ^ words[k]) * 0x100000001B3ull;
    return hash;
}
