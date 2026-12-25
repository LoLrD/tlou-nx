#include "programs.h"

#include <algorithm>
#include <stdio.h>
#include <string.h>
#include <unordered_map>
#include <vector>

#include "../../base/gpu/shader/pack.h"
#include "../../base/gpu/stretch/generated/switch.h"
#include "../../base/third_party/lz4/lz4.h"

extern "C" {
const char *switch_shader_file(void);
const char *switch_library_file(void);
}
uint8_t *cpu_of(uint64_t at, uint64_t size);
void trouble(const char *kind, const char *format, ...);

namespace {

constexpr u32 CODE_ALIGN = 256, OPENING = 32;

struct Head {
    u32 mark, head_size, control_size, code_size, programs_at, programs;
};

struct Code {
    Found found;
    u64 sum;
    u32 inside, size;
};

std::unordered_map<u64, std::vector<Code>> codes;
std::unordered_map<u64, Found> met;

u64 sum_of(const u8 *data, size_t size) {
    u64 sum = 0xCBF29CE484222325ull;
    for (size_t k = 0; k < size; ++k) sum = (sum ^ data[k]) * 0x100000001B3ull;
    return sum;
}

std::vector<u8> file_read(const char *path) {
    FILE *file = fopen(path, "rb");
    if (!file) return {};
    fseek(file, 0, SEEK_END);
    std::vector<u8> data((size_t)ftell(file));
    fseek(file, 0, SEEK_SET);
    data.resize(fread(data.data(), 1, data.size(), file));
    fclose(file);
    return data;
}

void code_keep(Found found, const u8 *dksh) {
    Head head;
    u32 about[3];
    memcpy(&head, dksh, sizeof head);
    memcpy(about, dksh + head.programs_at, sizeof about);
    const u8 *code = dksh + head.control_size;
    found.registers = about[2];
    codes[sum_of(code + about[1], OPENING)].push_back({found, sum_of(code, head.code_size), about[1], head.code_size});
}

void code_add(const PackEntry &entry, const u8 *dksh, bool fast) {
    code_keep({entry.hash, entry.whole, entry.variant, fast ? entry.split : 1, fast ? entry.wide : 0, entry.buffer_count, entry.texture_count, entry.storage_count, 0, true, fast}, dksh);
}

void own_add(void) {
    code_keep({.hash = 1, .whole = 1, .split = 1, .known = true}, screen_code);
    u64 number = 1;
    for (const u8 *own : {easu_code, rcas_code, mako_code}) ++number, code_keep({.hash = number, .whole = number, .split = 1, .textures = 1, .known = true}, own);
}

bool pack_read(void) {
    own_add();
    std::vector<u8> data = file_read(switch_library_file());
    if (data.empty()) data = file_read(switch_shader_file());
    PackHead head = {};
    memcpy(&head, data.data(), std::min(sizeof head, data.size()));
    if (head.mark != PACK_MARK || head.entry_size != sizeof(PackEntry) || head.bytes != data.size()) {
        trouble("stand", "the pack of shaders has another layout than this code");
        return false;
    }
    const PackProgram *programs = (const PackProgram *)&data[sizeof head];
    const char *dictionary = (const char *)(programs + head.programs);
    std::vector<u8> plain;
    for (u32 k = 0; k < head.programs; ++k) {
        const PackProgram &program = programs[k];
        if (program.scene && program.scene != head.scene) continue;
        plain.resize(program.plain);
        int size = LZ4_decompress_safe_usingDict((const char *)&data[program.at], (char *)plain.data(), (int)program.packed, (int)program.plain, dictionary, (int)head.dictionary);
        if (size != (int)program.plain) {
            trouble("stand", "shader %016llx is broken in the pack", program.hash);
            continue;
        }
        const PackEntry *entries = (const PackEntry *)plain.data();
        for (u32 n = 0; n < program.variants; ++n) {
            if (entries[n].code_size) code_add(entries[n], &plain[entries[n].code_at], false);
            if (entries[n].fast_size) code_add(entries[n], &plain[entries[n].fast_at], true);
        }
    }
    return true;
}

Found search(u64 at) {
    const u8 *opening = cpu_of(at, OPENING);
    if (!opening) return {};
    auto near = codes.find(sum_of(opening, OPENING));
    if (near == codes.end()) return {};
    for (const Code &one : near->second) {
        const u8 *there = (at - one.inside) % CODE_ALIGN ? nullptr : cpu_of(at - one.inside, one.size);
        if (there && sum_of(there, one.size) == one.sum) return one.found;
    }
    return {};
}

}

Found program_at(uint64_t at) {
    static const bool ready = pack_read();
    auto [place, fresh] = met.try_emplace(at);
    if (fresh && ready) place->second = search(at);
    return place->second;
}
