#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

#include "api/gcn_shader_internal.h"
#include "gpu/shader/profile.h"
#include "gpu/shader/record.h"
#include "shader_recompiler/frontend/decode.h"
#include "shader_recompiler/frontend/opcodes.h"

namespace {

using Shader::SrtOp;
using Words = std::vector<uint32_t>;

constexpr uint32_t THREE_FLOATS = 0x2006F3AC, FOUR_FLOATS = 0x20077FAC, STRIDE = 0x3FFF0000, STREAMS = 3, PLAIN_STREAMS = 2;
constexpr uint32_t SOME_PLACE = 0x100000, COLOR_FORMAT = 10 << 20, DEPTH_FORMAT = 2 << 20, PLAIN_IMAGE = 0x90000FAC, CUBE_IMAGE = 0xB0000FAC, ARRAY_IMAGE = 0xD0000FAC, SOME_RECORDS = 0x10000;
constexpr uint32_t SOME_SAMPLER[] = {0x92, 0xFFF000, 0x4000000, 0x40000000};
constexpr uint64_t TABLES = 0x500000000000ull;
constexpr uint64_t ADDRESS = 0xFFFFFFFFFFFFull, INVENTED = 0x600000000000ull, APART = 0x100000, CHUNK = 1024, LOOK = 32;
constexpr int TURNS = 6;

struct Job {
    RecordHead head;
    uint32_t number, code_size, flat_count, bare_size;
};

struct Layout {
    uint32_t three, four;
};

struct State {
    RecordHead head;
    Words flat;

    void change(const gcn_sharp_fetch &sharp, uint32_t word, uint32_t value) {
        if (sharp.kind && !(sharp.load_mask >> word & 1)) return;
        uint32_t at = sharp.kind ? sharp.offsets[word] : sharp.offsets[0] + word;
        if (at < std::size(head.user)) head.user[at] = value;
        if (at < flat.size()) flat[at] = value;
    }
};

struct Memory {
    std::map<uint64_t, uint32_t> words;
    const uint8_t *code;
    uint64_t code_at, code_size, invented;
    bool changed, bare;

    void put(uint64_t at, uint32_t word) {
        if (at >= code_at && at < code_at + code_size) return;
        if (bare && !word && words.contains(at)) return;
        auto [place, fresh] = words.try_emplace(at, word);
        changed |= fresh || place->second != word;
        place->second = word;
    }

    uint64_t pointer(uint64_t at) {
        invented += APART;
        if (!words.contains(at) || !words.contains(at + 4) || (bare && !words[at] && !words[at + 4])) put(at, (uint32_t)invented), put(at + 4, (uint32_t)(invented >> 32));
        return (words[at] | (uint64_t)words[at + 4] << 32) & ADDRESS;
    }
};

bool remember(void *context, uint64_t at, void *out, uint64_t size) {
    const Memory &memory = *(const Memory *)context;
    memset(out, 0, size);
    if (at >= memory.code_at && at < memory.code_at + APART) {
        uint64_t from = at - memory.code_at;
        if (from < memory.code_size) memcpy(out, memory.code + from, std::min(size, memory.code_size - from));
        return true;
    }
    for (uint64_t k = 0; k < size; k += 4)
        if (auto word = memory.words.find(at + k); word != memory.words.end()) memcpy((uint8_t *)out + k, &word->second, std::min<uint64_t>(4, size - k));
    return true;
}

gcn_shader *translate(const RecordHead &head, Memory &memory, std::string &why) {
    static const gcn_profile profile = profile_switch();
    gcn_compile_desc about = {};
    about.hw_stage = head.stage;
    about.sw_stage = head.runtime.sw_stage;
    about.code_addr = head.code;
    memcpy(about.user_data, head.user, sizeof about.user_data);
    about.runtime = &head.runtime;
    about.profile = &profile;
    about.read_guest = remember;
    about.read_ctx = &memory;
    char problem[512] = "";
    gcn_shader *made = nullptr;
    if (gcn_compile(&about, &made, problem, sizeof problem) == GCN_OK) return made;
    why = problem;
    return nullptr;
}

struct Values {
    Words stack;

    uint32_t pop() {
        uint32_t value = stack.back();
        stack.pop_back();
        return value;
    }

    template <typename Function>
    void both(Function function) {
        uint32_t second = pop(), first = pop();
        stack.push_back(function(first, second));
    }

    bool step(SrtOp op) {
        switch (op) {
        case SrtOp::Add: return both([](uint32_t a, uint32_t b) { return a + b; }), true;
        case SrtOp::Sub: return both([](uint32_t a, uint32_t b) { return a - b; }), true;
        case SrtOp::Mul: return both([](uint32_t a, uint32_t b) { return a * b; }), true;
        case SrtOp::Shl: return both([](uint32_t a, uint32_t b) { return a << (b & 31); }), true;
        case SrtOp::Shr: return both([](uint32_t a, uint32_t b) { return a >> (b & 31); }), true;
        case SrtOp::And: return both([](uint32_t a, uint32_t b) { return a & b; }), true;
        case SrtOp::Or: return both([](uint32_t a, uint32_t b) { return a | b; }), true;
        case SrtOp::Xor: return both([](uint32_t a, uint32_t b) { return a ^ b; }), true;
        case SrtOp::UMin: return both([](uint32_t a, uint32_t b) { return std::min(a, b); }), true;
        case SrtOp::UMax: return both([](uint32_t a, uint32_t b) { return std::max(a, b); }), true;
        case SrtOp::ULt: return both([](uint32_t a, uint32_t b) { return (uint32_t)(a < b); }), true;
        case SrtOp::SLt: return both([](uint32_t a, uint32_t b) { return (uint32_t)((int32_t)a < (int32_t)b); }), true;
        case SrtOp::Not: return stack.push_back(~pop()), true;
        case SrtOp::BfeU: {
            uint32_t count = pop(), offset = pop() & 31, base = pop();
            return stack.push_back(base >> offset & (count >= 32 ? ~0u : (1u << count) - 1)), true;
        }
        default: return false;
        }
    }
};

void restore(const Words &program, const RecordHead &head, const Words &flat, Memory &memory) {
    std::vector<uint64_t> kept;
    Values values;
    uint64_t current = 0;
    memory.changed = false;
    memory.invented = INVENTED;
    auto copy = [&](uint64_t from, uint32_t to) {
        if (to < flat.size()) memory.put(current + from * 4, flat[to]);
    };
    auto enter = [&](uint64_t next) { kept.push_back(current), current = next; };
    for (size_t at = 0; at < program.size();) {
        SrtOp op = (SrtOp)program[at++];
        const uint32_t *rest = &program[at];
        if (values.step(op)) continue;
        switch (op) {
        case SrtOp::PushPtrUd: enter((head.user[rest[0]] | (uint64_t)head.user[rest[0] + 1] << 32) & ADDRESS), at += 1; break;
        case SrtOp::PushPtrImm: enter(memory.pointer(current + rest[0] * 4ull)), at += 1; break;
        case SrtOp::PushPtrDyn: enter(memory.pointer(current + values.pop() * 4ull)); break;
        case SrtOp::PopPtr: current = kept.back(), kept.pop_back(); break;
        case SrtOp::CopyImm: copy(rest[0], rest[1]), at += 2; break;
        case SrtOp::CopyDyn: copy(values.pop(), rest[0]), at += 1; break;
        case SrtOp::LoadFlat: values.stack.push_back(rest[0] < flat.size() ? flat[rest[0]] : 0), at += 1; break;
        case SrtOp::Imm: values.stack.push_back(rest[0]), at += 1; break;
        case SrtOp::StorePtr: at += 1; break;
        default: return;
        }
    }
}

void write(FILE *file, uint64_t at, const void *data, uint64_t size) {
    RecordRead about = {at, size};
    fwrite(&about, sizeof about, 1, file);
    fwrite(data, 1, size, file);
}

void save(const std::filesystem::path &path, const RecordHead &head, const Memory &memory) {
    FILE *file = fopen(path.c_str(), "wb");
    fwrite(&head, sizeof head, 1, file);
    std::vector<uint8_t> code(memory.code, memory.code + memory.code_size);
    code.resize((code.size() / CHUNK + 1) * CHUNK + LOOK);
    write(file, memory.code_at, code.data(), code.size());
    for (auto first = memory.words.begin(); first != memory.words.end();) {
        Words run;
        auto next = first;
        for (; next != memory.words.end() && next->first == first->first + run.size() * 4; ++next) run.push_back(next->second);
        write(file, first->first, run.data(), run.size() * 4);
        first = next;
    }
    fclose(file);
}

Memory remembered(const Job &job, const uint8_t *code, const Words &program, const State &state) {
    Memory memory = {{}, code, job.head.code, job.code_size, 0, false, job.bare_size > 0};
    int turns = 0;
    do restore(program, state.head, state.flat, memory);
    while (memory.changed && ++turns < TURNS);
    return memory;
}

struct Stream {
    gcn_sharp_fetch sharp;
    uint32_t word;
    bool four;
};

std::vector<Stream> streams_of(const gcn_shader *shader, const Layout &layout, const State &state) {
    std::vector<Stream> streams;
    gcn_shader_info info;
    gcn_shader_get_info(shader, &info);
    bool four = false;
    for (uint32_t k = 0; k < info.num_buffers && streams.size() < STREAMS; ++k) {
        gcn_buffer_binding binding;
        uint32_t words[4];
        gcn_shader_get_buffer(shader, k, &binding);
        if (binding.is_written || !gcn_shader_fetch_buffer_sharp(shader, k, state.flat.data(), state.head.code, words)) break;
        bool wide = words[3] == FOUR_FLOATS;
        if ((!wide && words[3] != THREE_FLOATS) || (wide && four) || (words[1] & STRIDE) >> 16 != (wide ? layout.four : layout.three)) break;
        four |= wide;
        streams.push_back({binding.sharp, words[1], wide});
    }
    if (!four && streams.size() > PLAIN_STREAMS) streams.resize(PLAIN_STREAMS);
    return streams;
}

std::vector<State> laid_out(const gcn_shader *shader, const std::vector<Layout> &layouts, const State &state) {
    std::vector<State> states;
    for (const Layout &layout : layouts) {
        std::vector<Stream> streams = streams_of(shader, layout, state);
        if (streams.empty()) continue;
        for (const Layout &other : layouts) {
            if (&other == &layout) continue;
            std::vector<Stream> bent;
            std::copy_if(streams.begin(), streams.end(), std::back_inserter(bent), [&](const Stream &stream) { return !stream.four || other.four; });
            State made = state;
            for (const Stream &stream : bent) {
                made.change(stream.sharp, 1, (stream.word & ~STRIDE) | (stream.four ? other.four : other.three) << 16);
                if (&stream == &bent.front() || &stream == &bent.back()) states.push_back(made);
            }
        }
    }
    return states;
}

std::vector<State> filled(const gcn_shader *shader, const State &state) {
    gcn_shader_info info;
    gcn_shader_get_info(shader, &info);
    State made = state;
    bool changed = false;
    for (uint32_t k = 0; k < info.num_images; ++k) {
        gcn_image_binding binding;
        uint32_t words[8];
        gcn_shader_get_image(shader, k, &binding);
        if (binding.is_storage || binding.table != UINT32_MAX || gcn_shader_fetch_image_sharp(shader, k, state.flat.data(), words)) continue;
        made.change(binding.sharp, 0, SOME_PLACE);
        made.change(binding.sharp, 1, binding.is_depth ? DEPTH_FORMAT : COLOR_FORMAT);
        made.change(binding.sharp, 2, 0);
        made.change(binding.sharp, 3, binding.is_array ? ARRAY_IMAGE : PLAIN_IMAGE);
        changed = true;
    }
    return changed ? std::vector<State>{made} : std::vector<State>{};
}

struct Given {
    uint32_t second, fourth;
};

struct Tables {
    std::map<uint32_t, std::string> paths;
    std::set<uint32_t> flags;

    explicit Tables(const Words &program) {
        std::vector<std::string> kept;
        std::vector<uint32_t> asked;
        std::string now;
        for (size_t at = 0; at < program.size();) {
            SrtOp op = (SrtOp)program[at++];
            const uint32_t *rest = &program[at];
            if (op == SrtOp::LoadFlat) asked.push_back(rest[0]);
            else if (op == SrtOp::ClearUnless) flags.insert(asked.begin(), asked.end());
            if (op < SrtOp::LoadFlat || op == SrtOp::ClearUnless) asked.clear();
            switch (op) {
            case SrtOp::PushPtrUd: kept.push_back(now), now = "s" + std::to_string(rest[0]), at += 1; break;
            case SrtOp::PushPtrImm: kept.push_back(now), now += "." + std::to_string(rest[0]), at += 1; break;
            case SrtOp::PopPtr: now = kept.back(), kept.pop_back(); break;
            case SrtOp::CopyImm: paths[rest[1]] = now + "." + std::to_string(rest[0]), at += 2; break;
            case SrtOp::ClearUnless: at += 2; break;
            case SrtOp::LoadFlat: case SrtOp::Imm: at += 1; break;
            default:
                if (op < SrtOp::Add || op > SrtOp::BfeU) return;
            }
        }
    }

    std::string path(const gcn_sharp_fetch &sharp) const {
        auto known = paths.find(sharp.offsets[0]);
        return known == paths.end() ? "s" + std::to_string(sharp.offsets[0]) : known->second;
    }
};

std::set<std::string> cubes_of(const uint8_t *code, uint32_t size) {
    using namespace Shader::Gcn;
    constexpr uint32_t ADDRESSES = 6, SHARP = 8;
    Words words(size / 4);
    memcpy(words.data(), code, words.size() * 4);
    GcnCodeSlice slice(words.data(), words.data() + words.size());
    GcnDecodeContext decoder;
    std::map<uint32_t, std::string> loaded;
    std::set<uint32_t> faces;
    std::set<std::string> cubes;
    while (!slice.atEnd()) {
        GcnInst inst = decoder.decodeInstruction(slice);
        if (inst.encoding == InstEncoding::SMRD && inst.opcode >= Opcode::S_LOAD_DWORD && inst.opcode <= Opcode::S_LOAD_DWORDX16) {
            uint32_t base = inst.src[0].code * 2;
            std::string from = loaded.contains(base) ? loaded[base] : "s" + std::to_string(base);
            for (uint32_t k = 0; k < 1u << ((uint32_t)inst.opcode - (uint32_t)Opcode::S_LOAD_DWORD); ++k) loaded[inst.dst[0].code + k] = from + "." + std::to_string(inst.control.smrd.offset + k);
        } else if (inst.encoding == InstEncoding::MIMG) {
            bool cube = std::any_of(faces.begin(), faces.end(), [&](uint32_t face) { return face - inst.src[0].code < ADDRESSES; });
            for (uint32_t k = 1; cube && k < 4; ++k)
                if (uint32_t sharp = inst.src[k].code * 4; loaded.contains(sharp) && loaded.contains(sharp + SHARP - 1)) cubes.insert(loaded[sharp]), cube = false;
            for (uint32_t k = 0; k < 4; ++k) faces.erase(inst.dst[0].code + k);
        } else if (inst.dst_count && inst.dst[0].field == OperandField::VectorGPR) {
            faces.erase(inst.dst[0].code);
            if (inst.opcode == Opcode::V_CUBEID_F32) faces.insert(inst.dst[0].code);
        }
    }
    return cubes;
}

void point_tables(const Words &program, State &state) {
    uint64_t place = TABLES;
    for (size_t at = 0; at + 1 < program.size(); ++at) {
        uint32_t first = program[at + 1];
        if ((SrtOp)program[at] != SrtOp::PushPtrUd || first + 1 >= std::size(state.head.user) || state.head.user[first + 1]) continue;
        place += APART;
        state.head.user[first] = state.flat[first] = (uint32_t)place;
        state.head.user[first + 1] = state.flat[first + 1] = (uint32_t)(place >> 32);
    }
}

std::string place_of(uint32_t place) {
    std::string path = "s" + std::to_string(place >> 24 & 15);
    if (place >> 28 > 1) path += "." + std::to_string(place >> 12 & 0xFFF);
    if (place >> 28 > 2) path += "." + std::to_string(place & 0xFFF);
    return path;
}

State invented(const gcn_shader *shader, const Job &job, const uint8_t *code, const Words &program, const Words &streams) {
    gcn_shader_info info;
    gcn_shader_get_info(shader, &info);
    State state = {job.head, Words(std::max<uint32_t>(info.flatbuf_size_dw, 16))};
    point_tables(program, state);
    Tables tables(program);
    std::map<std::string, Given> given;
    for (size_t at = 0; at + 2 < streams.size(); at += 3) given[place_of(streams[at])] = {streams[at + 1], streams[at + 2]};
    for (uint32_t k = 0; k < info.num_buffers; ++k) {
        gcn_buffer_binding binding;
        gcn_shader_get_buffer(shader, k, &binding);
        if (binding.type != GCN_BUFFER_GUEST) continue;
        auto known = given.find(tables.path(binding.sharp));
        Given words = known == given.end() ? Given() : known->second;
        state.change(binding.sharp, 0, SOME_PLACE), state.change(binding.sharp, 1, words.second), state.change(binding.sharp, 2, SOME_RECORDS), state.change(binding.sharp, 3, words.fourth);
    }
    for (uint32_t k = 0; k < info.num_samplers; ++k) {
        gcn_sampler_binding binding;
        gcn_shader_get_sampler(shader, k, &binding);
        for (uint32_t word = 0; word < std::size(SOME_SAMPLER); ++word) state.change(binding.sharp, word, SOME_SAMPLER[word]);
    }
    for (uint32_t flag : tables.flags)
        if (flag < state.flat.size()) state.flat[flag] = ~0u;
    std::vector<State> full = filled(shader, state);
    if (!full.empty()) state = full[0];
    std::set<std::string> cubes = cubes_of(code, job.bare_size);
    for (uint32_t k = 0; k < info.num_images; ++k) {
        gcn_image_binding binding;
        gcn_shader_get_image(shader, k, &binding);
        std::string path = tables.path(binding.sharp);
        if (cubes.contains(path)) state.change(binding.sharp, 3, CUBE_IMAGE);
        if (!given.contains(path)) continue;
        state.change(binding.sharp, 0, SOME_PLACE), state.change(binding.sharp, 1, given[path].second), state.change(binding.sharp, 2, 0), state.change(binding.sharp, 3, given[path].fourth);
    }
    return state;
}

std::optional<State> completed(const Job &job, const uint8_t *code, const Words &program, State state) {
    std::string why;
    for (int turn = 0; turn < TURNS; ++turn) {
        Memory memory = remembered(job, code, program, state);
        gcn_shader *made = translate(state.head, memory, why);
        if (!made) return std::nullopt;
        std::vector<State> next = filled(made, state);
        gcn_shader_destroy(made);
        if (next.empty()) break;
        state = next[0];
    }
    return state;
}

bool foresee(const std::filesystem::path &folder, const std::vector<Layout> &layouts, const Job &job, const uint8_t *code, const Words &flat) {
    State state = {job.head, flat};
    Memory memory = {{}, code, job.head.code, job.code_size, 0, false, false};
    std::string why;
    gcn_shader *made = translate(state.head, memory, why);
    if (!made) return fprintf(stderr, "%016llx stage %u: %s\n", (unsigned long long)job.head.hash, job.head.stage, why.c_str()), false;
    Words program = made->info.srt_info.program;
    if (job.bare_size) state = invented(made, job, code, program, flat);
    gcn_shader_destroy(made);
    if (job.bare_size) {
        std::optional<State> whole = completed(job, code, program, state);
        if (!whole) return false;
        state = *whole;
    }
    memory = remembered(job, code, program, state);
    char name[64];
    int length = snprintf(name, sizeof name, "%016llx_%u_", (unsigned long long)job.head.hash, job.head.stage);
    snprintf(name + length, sizeof name - (size_t)length, "f%03u.rec", job.number);
    save(folder / name, state.head, memory);
    made = translate(state.head, memory, why);
    std::vector<State> others = job.head.stage == GCN_HW_VS ? laid_out(made, layouts, state) : filled(made, state);
    gcn_shader_destroy(made);
    for (size_t k = 0; k < others.size(); ++k) {
        snprintf(name + length, sizeof name - (size_t)length, "g%03u_%zu.rec", job.number, k);
        save(folder / name, others[k].head, remembered(job, code, program, others[k]));
    }
    return true;
}

int work(const std::vector<uint8_t> &data, const std::filesystem::path &folder, const std::vector<Layout> &layouts, uint32_t part, uint32_t parts) {
    uint32_t count = 0, good = 0;
    for (size_t at = 0; at < data.size(); ++count) {
        Job job;
        memcpy(&job, &data[at], sizeof job);
        const uint8_t *code = &data[at + sizeof job];
        Words flat(job.flat_count);
        memcpy(flat.data(), code + job.code_size, flat.size() * 4);
        at += sizeof job + job.code_size + flat.size() * 4;
        if (count % parts == part) good += foresee(folder, layouts, job, code, flat);
    }
    uint32_t mine = (count + parts - 1 - part) / parts;
    if (good != mine) fprintf(stderr, "%u of %u states were not foreseen\n", mine - good, mine);
    return 0;
}

}

int main(int, char **arguments) {
    std::ifstream file(arguments[1], std::ios::binary), layout_file(arguments[4]);
    std::vector<uint8_t> data(std::istreambuf_iterator<char>(file), {});
    std::vector<Layout> layouts;
    for (Layout layout; layout_file >> layout.three >> layout.four;) layouts.push_back(layout);
    uint32_t parts = (uint32_t)atoi(arguments[3]);
    for (uint32_t part = 0; part < parts; ++part)
        if (!fork()) _exit(work(data, arguments[2], layouts, part, parts));
    int failed = 0;
    for (uint32_t part = 0; part < parts; ++part) {
        int status;
        wait(&status);
        failed |= status;
    }
    if (failed) fprintf(stderr, "a part of the shaders was not foreseen\n");
    return failed != 0;
}
