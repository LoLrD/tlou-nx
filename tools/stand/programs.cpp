#include "programs.h"

#include <stdio.h>
#include <string.h>
#include <unordered_map>
#include <vector>

#include "../../base/gpu/shader/pack.h"

extern "C" const char *switch_shader_file(void);
uint8_t *cpu_of(uint64_t at, uint64_t size);

namespace {

constexpr u32 CODE_ALIGN = 256;

struct Head {
    u32 mark, head_size, control_size, code_size, programs_at, programs;
};

std::vector<u8> pack;
std::unordered_map<u64, Found> found;

bool lies_at(u64 at, u64 in_pack, u32 size, u32 *registers) {
    if (!size) return false;
    Head head;
    u32 about[3];
    memcpy(&head, pack.data() + in_pack, sizeof head);
    memcpy(about, pack.data() + in_pack + head.programs_at, sizeof about);
    if ((at - about[1]) % CODE_ALIGN) return false;
    const u8 *there = cpu_of(at - about[1], head.code_size);
    *registers = about[2];
    return there && !memcmp(there, pack.data() + in_pack + head.control_size, head.code_size);
}

Found search(u64 at) {
    const PackHead *head = (const PackHead *)pack.data();
    const PackEntry *entries = (const PackEntry *)(head + 1);
    for (u64 k = 0; k < head->count; ++k) {
        const PackEntry &one = entries[k];
        u32 registers = 0;
        bool plain = lies_at(at, one.code_at, one.code_size, &registers), fast = !plain && lies_at(at, one.fast_at, one.fast_size, &registers);
        if (plain || fast) return {one.hash, one.variant, fast ? one.split : 1, fast ? one.wide : 0, one.buffer_count, one.texture_count, one.storage_count, registers, true, fast};
    }
    return {};
}

bool pack_read(void) {
    FILE *file = fopen(switch_shader_file(), "rb");
    if (!file) return false;
    fseek(file, 0, SEEK_END);
    pack.resize((size_t)ftell(file));
    fseek(file, 0, SEEK_SET);
    pack.resize(fread(pack.data(), 1, pack.size(), file));
    fclose(file);
    return pack.size() > sizeof(PackHead);
}

}

Found program_at(u64 at) {
    static const bool ready = pack_read();
    auto [place, fresh] = found.try_emplace(at);
    if (fresh && ready) place->second = search(at);
    return place->second;
}
