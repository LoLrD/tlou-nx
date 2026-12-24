#pragma once

#include <stdint.h>

struct Found {
    uint64_t hash;
    uint32_t variant, split, wide, buffers, textures, pictures, registers;
    bool known, fast;
};

Found program_at(uint64_t at);
