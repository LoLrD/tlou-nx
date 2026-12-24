#include "stopped.h"

#include <stdio.h>
#include <string.h>
#include <string>
#include <unordered_map>

#include "../shader/catalog.h"
#include "../shader/profile.h"
#include "memory_switch.h"

namespace {

constexpr u32 KEPT = 512, CODE_BLOCK = 4 << 20, EXPORTS = 600, SIMILAR = 16, CODE_END = DK_SHADER_CODE_UNUSABLE_SIZE;

struct Program {
    std::vector<Built *> variants;
    std::vector<const gcn_shader *> list;
    std::unordered_map<u64, u32> chosen;
    bool simple, rated;
    u32 missed, drawn_similar, left_out;
    CatalogName name;
    Program *similar;
};

struct Kept {
    u64 code, frame;
    u32 stage;
    Program *program;
};

struct DkshHead {
    u32 mark, head_size, control_size, code_size, programs_at, programs;
};

gcn_profile profile;
std::vector<u8> pack;
std::unordered_map<u64, std::vector<const PackEntry *>> catalog, starts;
std::unordered_map<u64, Program> programs;
CatalogPlaces looks;
Kept kept[KEPT];
std::unordered_map<u64, DkShader> placed;
std::vector<Placed> places;
DkMemBlock code_block;
u32 code_used = CODE_BLOCK, code_blocks, code_total;
u64 built_count, missing, broken, chosen_fast, chosen_slow, similar_programs, similar_draws;

u64 key_of(u64 hash, u32 stage) { return hash * 0x9E3779B97F4A7C15ull ^ stage; }

void code_room(u32 size) {
    if (code_used + size + CODE_END <= CODE_BLOCK) return;
    if (size + CODE_END > CODE_BLOCK) stop("a shader of %u KB does not fit a block of code", size >> 10);
    DkMemBlockMaker about;
    dkMemBlockMakerDefaults(&about, device, CODE_BLOCK);
    about.flags = DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached | DkMemBlockFlags_Code;
    code_block = dkMemBlockCreate(&about);
    if (!code_block) stop("no memory for shader code");
    memory_add(code_block, CODE_BLOCK, MEMORY_CODE);
    code_used = 0;
    ++code_blocks;
}

const DkShader *code_place(u64 code_at, u32 size) {
    if (!size) return nullptr;
    auto [at, fresh] = placed.try_emplace(code_at);
    DkShader *shader = &at->second;
    if (fresh) {
        const u8 *data = pack.data() + code_at;
        DkshHead head;
        memcpy(&head, data, sizeof head);
        code_room(head.code_size);
        memcpy((u8 *)dkMemBlockGetCpuAddr(code_block) + code_used, data + head.control_size, head.code_size);
        DkShaderMaker about;
        dkShaderMakerDefaults(&about, code_block, code_used);
        about.control = data;
        about.programId = 0;
        dkShaderInitialize(shader, &about);
        places.push_back({code_at, dkMemBlockGetGpuAddr(code_block) + code_used, head.code_size});
        u32 room = (head.code_size + DK_SHADER_CODE_ALIGNMENT - 1) & ~(DK_SHADER_CODE_ALIGNMENT - 1);
        code_used += room;
        code_total += room;
        barrier_wanted();
    }
    return dkShaderIsValid(shader) ? shader : nullptr;
}

Built *build(const PackEntry *entry, u64 code) {
    Built *shader = new Built();
    char problem[256] = "";
    if (gcn_shader_deserialize(pack.data() + entry->blob_at, entry->blob_size, code, &shader->shader, problem, sizeof problem) != GCN_OK) stop("shader %016llx is not readable: %s", entry->hash, problem);
    gcn_shader_get_info(shader->shader, &shader->info);
    shader->buffers.resize(shader->info.num_buffers);
    shader->images.resize(shader->info.num_images);
    shader->samplers.resize(shader->info.num_samplers);
    for (u32 k = 0; k < shader->info.num_buffers; ++k) gcn_shader_get_buffer(shader->shader, k, &shader->buffers[k]);
    for (u32 k = 0; k < shader->info.num_images; ++k) gcn_shader_get_image(shader->shader, k, &shader->images[k]);
    for (u32 k = 0; k < shader->info.num_samplers; ++k) gcn_shader_get_sampler(shader->shader, k, &shader->samplers[k]);
    shader->pack = entry;
    shader->code = code_place(entry->code_at, entry->code_size);
    shader->fast = option(entry->stage == GCN_HW_CS ? SET_FAST_COMPUTE : SET_FAST_PIXELS) ? code_place(entry->fast_at, entry->fast_size) : nullptr;
    if (!shader->code && broken++ < 20) say("shader %016llx variant %u has no code", entry->hash, entry->variant);
    gcn_shader_release_code(shader->shader, 1);
    ++built_count;
    return shader;
}

void fill(Program &program, const std::vector<const PackEntry *> &entries, u64 code) {
    for (const PackEntry *entry : entries) {
        program.variants.push_back(build(entry, code));
        program.list.push_back(program.variants.back()->shader);
        program.rated |= entry->rated;
    }
    program.simple = !program.list.empty() && catalog_simple(program.list.data(), program.list.size());
}

Program *program_of(u64 code, u32 stage) {
    Kept &last = kept[(code >> 8 ^ stage) % KEPT];
    if (last.code == code && last.stage == stage && last.frame == frame_number) return last.program;
    if (!guest_present(code, 256)) return nullptr;
    auto found = programs.find(looks.look(code, stage, guest_read));
    if (found == programs.end()) {
        CatalogName name = looks.learn(code, stage, guest_read);
        if (!name.whole) stop("the code of shader %016llx is not readable to its end", name.name);
        auto [place, fresh] = programs.try_emplace(looks.look(code, stage, guest_read));
        place->second.name = name;
        auto known = catalog.find(key_of(name.whole, stage));
        if (fresh && known != catalog.end()) fill(place->second, known->second, code);
        found = place;
    }
    last = {code, frame_number, stage, &found->second};
    return &found->second;
}

Program &similar_of(Program &program, u64 code, u32 stage) {
    if (program.similar) return *program.similar;
    program.similar = new Program();
    std::vector<const PackEntry *> entries;
    auto known = starts.find(key_of(program.name.name, stage));
    if (known != starts.end())
        for (const PackEntry *entry : known->second)
            if (entry->whole != program.name.whole && entries.size() < SIMILAR) entries.push_back(entry);
    fill(*program.similar, entries, code);
    return *program.similar;
}

void flatten(const Built *shader, Stage *out) {
    out->flat.resize(shader->info.flatbuf_size_dw > 16 ? shader->info.flatbuf_size_dw : 16);
    guest_reads_begin();
    gcn_shader_build_flatbuf(shader->shader, out->user, guest_read_ready, nullptr, out->flat.data(), out->flat.size());
}

}

const AmdGpu::Regs &registers_of(const GpuState *state) { return *reinterpret_cast<const AmdGpu::Regs *>(state->registers); }

void shaders_start(void) {
    profile = profile_switch();
    std::string path = switch_shader_file();
    FILE *file = fopen(path.c_str(), "rb");
    if (!file) stop("no shaders at %s", path.c_str());
    fseek(file, 0, SEEK_END);
    pack.resize((size_t)ftell(file));
    fseek(file, 0, SEEK_SET);
    if (fread(pack.data(), 1, pack.size(), file) != pack.size()) stop("cannot read %s", path.c_str());
    fclose(file);
    const PackHead *head = (const PackHead *)pack.data();
    if (head->mark != PACK_MARK || head->entry_size != sizeof(PackEntry)) stop("%s is from another version", path.c_str());
    const PackEntry *entries = (const PackEntry *)(head + 1);
    for (u64 k = 0; k < head->count; ++k) {
        catalog[key_of(entries[k].whole, entries[k].stage)].push_back(&entries[k]);
        starts[key_of(entries[k].hash, entries[k].stage)].push_back(&entries[k]);
    }
    say("shaders: %llu variants of %zu programs", head->count, catalog.size());
}

static bool choose(Program &program, gcn_runtime_info runtime, Stage *out) {
    if (program.variants.empty()) return false;
    if (!program.rated) runtime.vs_sw.step_rate_0 = runtime.vs_sw.step_rate_1 = 1;
    const std::vector<const gcn_shader *> &list = program.list;
    flatten(program.variants[0], out);
    u64 key = program.simple ? catalog_key(list[0], &program.variants[0]->info, out->flat.data(), out->user, out->code, &runtime, guest_read) : 0;
    auto known = program.simple ? program.chosen.find(key) : program.chosen.end();
    int found = known == program.chosen.end() ? -1 : (int)known->second;
    if (found < 0) {
        found = gcn_shader_find_compatible_flat(list.data(), (u32)list.size(), out->user, out->flat.data(), out->flat.size(), &runtime, guest_read, nullptr);
        if (program.simple && found >= 0) program.chosen[key] = (u32)found;
        ++chosen_slow;
    } else {
        ++chosen_fast;
    }
    if (found < 0) return false;
    out->shader = program.variants[(size_t)found];
    if (found && !gcn_shader_same_srt(list[0], list[(size_t)found])) flatten(out->shader, out);
    return true;
}

static bool choose_similar(Program &program, const gcn_runtime_info &runtime, u32 stage, Stage *out) {
    if (stage != GCN_HW_PS || !choose(similar_of(program, out->code, stage), runtime, out) || !out->shader->code) return false;
    if (!program.drawn_similar++ && similar_programs++ < 200) say("shader %016llx (%016llx) is not known, drawn with the similar %016llx variant %u", program.name.name, program.name.whole, out->shader->pack->whole, out->shader->pack->variant);
    ++similar_draws;
    return true;
}

bool shader_prepare(const GpuState *state, gcn_hw_stage stage, Stage *out) {
    out->shader = nullptr;
    if (!gcn_stage_from_regs(state->registers, REGISTERS, stage, &out->code, out->user)) return false;
    Program *program = program_of(out->code, stage);
    if (!program) return false;
    gcn_runtime_info runtime;
    gcn_runtime_info_from_regs(state->registers, REGISTERS, stage, catalog_stage(stage), &profile, &runtime);
    if (choose(*program, runtime, out)) return out->shader->code;
    if (program->missed++ < EXPORTS) shader_export(state, stage, program->name, out->code, out->user);
    if (choose_similar(*program, runtime, stage, out)) return true;
    out->shader = nullptr;
    if (!program->left_out++ && missing++ < 200) say("missing shader %016llx (%016llx) stage %u, %zu variants known", program->name.name, program->name.whole, stage, program->variants.size());
    return false;
}

const std::vector<Placed> &shaders_placed(void) { return places; }

void shaders_print(void) {
    say("shaders: %llu loaded, %u KB of code in %u blocks, %llu programs missing, %llu without code; choice %llu fast, %llu slow", built_count, code_total >> 10, code_blocks, missing, broken, chosen_fast, chosen_slow);
    say("shaders: %llu programs drawn with a similar one, %llu draws", similar_programs, similar_draws);
}
