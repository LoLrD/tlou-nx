#pragma once

#include "blocks.h"
#include "calls.h"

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

const std::vector<Placed> &shaders_placed(void);
void record_start(void);
void stopped_known(const Stopped &stopped);
const u8 *memory_cpu(DkGpuAddr at, u64 size);
bool record_write(const Stopped &stopped);
