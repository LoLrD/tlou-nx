#include "stand.h"

#include <dlfcn.h>
#include <map>
#include <stdio.h>
#include <string.h>

#include "shader.h"

namespace {

constexpr u32 REGION = 0x582, SLOTS = 32, REST = 1, BOUND = 16, STORAGE = 0x100 + 160 + 160, UNIFORMS = 0x100 + 32;

struct Tally {
    u64 runs, groups, time;
};

std::map<u64, Tally> tallies;
const ShaderCode *const *codes;
u32 code_count;

bool codes_open(void) {
    void *library = dlopen(getenv("STAND_CODE") ?: "out/stand/code/shaders.dylib", RTLD_NOW);
    if (!library) return trouble("stand", "no code of the compute shaders: %s", dlerror()), false;
    codes = (const ShaderCode *const *)dlsym(library, "shader_codes");
    code_count = *(const u32 *)dlsym(library, "shader_count");
    return true;
}

const ShaderCode *code_for(const Found &found) {
    static const bool ready = codes_open();
    const ShaderCode *plain = nullptr;
    for (u32 k = 0; ready && k < code_count; ++k) {
        if (codes[k]->hash != found.whole || codes[k]->variant != found.variant) continue;
        if (codes[k]->fast == found.fast) return codes[k];
        if (!codes[k]->fast) plain = codes[k];
    }
    return plain;
}

}

bool rereads(const Found &found) {
    const ShaderCode *code = code_for(found);
    return code && code->rereads;
}

namespace {

void slots_fill(const u8 *job, u32 count, Job &out) {
    const u64 *rest = count > BOUND ? (const u64 *)cpu_of(((const u64 *)(job + UNIFORMS))[REST], (count - BOUND) * 16ull) : nullptr;
    for (u32 k = 0; k < count && k < SLOTS; ++k) {
        u64 at = 0, size = 0;
        if (k < BOUND) memcpy(&at, job + STORAGE + 16 * k, 8), memcpy(&size, job + STORAGE + 16 * k + 8, 4);
        else if (rest) at = rest[2 * (k - BOUND)], size = rest[2 * (k - BOUND) + 1];
        out.slots[k] = {cpu_of(at, size), at, (u32)size};
    }
    for (u32 k = 0; k < 16; ++k) out.uniforms[k] = cpu_of(((const u64 *)(job + UNIFORMS))[k], 256);
}

Landing landing_of(u64 at) {
    Mapping where;
    return mapping_of(at, &where) ? LANDING_TAKEN : reserved(at) ? LANDING_EMPTY : LANDING_NOBODY;
}

void troubles_tell(u64 hash, const Job &job) {
    for (u32 k = 0; k < SLOTS; ++k) {
        const Trouble &one = job.troubles[k];
        const Slot &slot = job.slots[k];
        if (one.writes)
            trouble("writes", "compute shader %016llx writes past buffer %u: it has %u bytes at %#llx, %llu words went to bytes %llu to %llu, into %s", hash, k, slot.size, slot.gpu, one.writes, one.first_write, one.last_write, place_name(slot.gpu + one.first_write));
        if (one.lost) trouble("address", "compute shader %016llx touches buffer %u at %#llx, which the GPU was never given", hash, k, one.lost_at);
    }
}

}

void job_run(const u8 *raw) {
    const u32 *words = (const u32 *)raw;
    const Found found = program_at(address_of(TO_COMPUTE, REGION) + words[8]);
    if (!found.known) return;
    const ShaderCode *code = code_for(found);
    if (!code) return trouble("stand", "there is no text of compute shader %016llx variant %u, its writes are not checked", found.hash, found.variant);
    if (!code->run) return;
    Job job = {};
    job.groups[0] = words[12] / found.split, job.groups[1] = words[13] & 0xFFFF, job.groups[2] = words[13] >> 16;
    job.memory = cpu_of;
    job.landing = landing_of;
    job.keep = true;
    slots_fill(raw, found.buffers, job);
    u64 began = host_now();
    for (u32 z = 0; z < job.groups[2]; ++z)
        for (u32 y = 0; y < job.groups[1]; ++y)
            for (u32 x = 0; x < job.groups[0]; ++x) {
                u32 group[3] = {x, y, z};
                code->run(job, group);
            }
    Tally &tally = tallies[found.hash];
    ++tally.runs, tally.groups += (u64)job.groups[0] * job.groups[1] * job.groups[2], tally.time += host_now() - began;
    troubles_tell(found.hash, job);
}

void jobs_print(void) {
    for (const auto &[hash, tally] : tallies) say("STAND JOB %016llx: %llu runs, %llu groups, %.2f ms each", hash, tally.runs, tally.groups, (double)tally.time / 1e6 / (double)tally.runs);
}
