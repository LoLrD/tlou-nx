#pragma once

#include "calls.h"

enum MemoryKind : u32 { MEMORY_GAME, MEMORY_COMMANDS, MEMORY_UPLOAD, MEMORY_PICTURES, MEMORY_CODE, MEMORY_PICTURE_LIST, MEMORY_SAMPLER_LIST, MEMORY_OTHER };

struct Memory {
    DkGpuAddr gpu;
    const u8 *cpu;
    u64 size;
    MemoryKind kind;
};

struct Placed {
    u64 in_pack, offset, size;
};

struct Stopped {
    CallRange range;
    u32 suspects_end;
    DkCmdList list;
    u64 first_sent;
    DkGpuAddr mark;
    const char *why;
    const Call *calls;
    std::vector<Memory> memory;
};

void memory_add(DkMemBlock block, u64 size, MemoryKind kind);
const std::vector<Placed> &shaders_placed(void);
void record_start(void);
void stopped_known(const Stopped &stopped);
const u8 *memory_cpu(DkGpuAddr at, u64 size);
bool record_write(const Stopped &stopped);
