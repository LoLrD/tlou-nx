#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

#include "api/gcn_shader_internal.h"
#include "gpu/shader/profile.h"
#include "gpu/shader/record.h"

namespace {

using Shader::SrtOp;
using Words = std::vector<uint32_t>;

constexpr uint64_t ADDRESS = 0xFFFFFFFFFFFFull, INVENTED = 0x600000000000ull, APART = 0x100000, CHUNK = 1024, LOOK = 32;
constexpr int TURNS = 6;

struct Job {
    RecordHead head;
    uint32_t number, code_size, flat_count, rest;
};

struct Memory {
    std::map<uint64_t, uint32_t> words;
    const uint8_t *code;
    uint64_t code_at, code_size, invented;
    bool changed;

    void put(uint64_t at, uint32_t word) {
        auto [place, fresh] = words.try_emplace(at, word);
        changed |= fresh || place->second != word;
        place->second = word;
    }

    uint64_t pointer(uint64_t at) {
        invented += APART;
        if (!words.contains(at) || !words.contains(at + 4)) put(at, (uint32_t)invented), put(at + 4, (uint32_t)(invented >> 32));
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

void save(const std::filesystem::path &folder, const Job &job, const Memory &memory) {
    char name[64];
    snprintf(name, sizeof name, "%016llx_%u_f%03u.rec", (unsigned long long)job.head.hash, job.head.stage, job.number);
    FILE *file = fopen((folder / name).c_str(), "wb");
    fwrite(&job.head, sizeof job.head, 1, file);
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

bool foresee(const std::filesystem::path &folder, const Job &job, const uint8_t *code, const Words &flat) {
    Memory memory = {{}, code, job.head.code, job.code_size, 0, false};
    std::string why;
    gcn_shader *made = translate(job.head, memory, why);
    if (!made) return fprintf(stderr, "%016llx stage %u: %s\n", (unsigned long long)job.head.hash, job.head.stage, why.c_str()), false;
    int turns = 0;
    do restore(made->info.srt_info.program, job.head, flat, memory);
    while (memory.changed && ++turns < TURNS);
    gcn_shader_destroy(made);
    save(folder, job, memory);
    return true;
}

int work(const std::vector<uint8_t> &data, const std::filesystem::path &folder, uint32_t part, uint32_t parts) {
    uint32_t count = 0, good = 0;
    for (size_t at = 0; at < data.size(); ++count) {
        Job job;
        memcpy(&job, &data[at], sizeof job);
        const uint8_t *code = &data[at + sizeof job];
        Words flat(job.flat_count);
        memcpy(flat.data(), code + job.code_size, flat.size() * 4);
        at += sizeof job + job.code_size + flat.size() * 4;
        if (count % parts == part) good += foresee(folder, job, code, flat);
    }
    return good != (count + parts - 1 - part) / parts;
}

}

int main(int, char **arguments) {
    std::ifstream file(arguments[1], std::ios::binary);
    std::vector<uint8_t> data(std::istreambuf_iterator<char>(file), {});
    uint32_t parts = (uint32_t)atoi(arguments[3]);
    for (uint32_t part = 0; part < parts; ++part)
        if (!fork()) _exit(work(data, arguments[2], part, parts));
    int failed = 0;
    for (uint32_t part = 0; part < parts; ++part) {
        int status;
        wait(&status);
        failed |= status;
    }
    if (failed) fprintf(stderr, "some shaders were not foreseen\n");
    return failed != 0;
}
