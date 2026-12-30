#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "wait_check.h"

namespace program_check {

using Words = std::vector<uint64_t>;

constexpr uint32_t COMPUTE = 5, GRAPHICS_HEADER = 80, WORD = 8, GROUP = 4, PREDICATE_CLOCKS = 13, NO_PREDICATE = 7, ALWAYS = 7, CONVERTS = 51;
constexpr uint32_t EXIT = 0xE30, BRANCH = 0xE24, SET_PREDICATES = 0x509;
constexpr uint32_t RETURN_MARKS[] = {0xE27, 0xE29, 0xE2A, 0xE2B}, SELECTS[] = {0x5CA, 0x4CA, 0x38A, 0x39A};
constexpr uint32_t SETS[] = {0x5BB, 0x4BB, 0x36B, 0x37B, 0x5B8, 0x4B8, 0x368, 0x378, 0x5B6, 0x4B6, 0x366, 0x376, SET_PREDICATES};

template <size_t COUNT>
bool among(uint32_t kind, const uint32_t (&kinds)[COUNT]) {
    return std::find(std::begin(kinds), std::end(kinds), kind) != std::end(kinds);
}

inline uint32_t kind_of(uint64_t word) { return (uint32_t)(word >> 52); }
inline uint32_t predicate_at(uint64_t word, uint32_t bit) { return word >> bit & 7; }
inline uint32_t condition_of(uint64_t word) { return word >> 16 & 15; }
inline bool jumps(uint32_t kind) { return kind == BRANCH || among(kind, RETURN_MARKS); }
inline bool sets(uint64_t word) { return among(kind_of(word), SETS); }
inline bool selects(uint64_t word) { return among(kind_of(word), SELECTS) && !(word >> CONVERTS & 1); }

inline Words words_of(const std::vector<uint8_t> &dksh) {
    uint32_t head[6], program[5];
    memcpy(head, dksh.data(), sizeof head);
    memcpy(program, &dksh[head[4]], sizeof program);
    uint32_t first = program[1] + (program[0] == COMPUTE ? 0 : GRAPHICS_HEADER), last = program[4] ? program[3] : head[3];
    Words words((last - first) / WORD);
    memcpy(words.data(), &dksh[head[2] + first], words.size() * WORD);
    return words;
}

inline int64_t landing(const Words &words, uint32_t at) { return (int64_t)(at + 1) * WORD + ((int64_t)(words[at] << 20) >> 40); }

inline bool ends(const Words &words) {
    bool leaves = false;
    for (uint32_t at = 0; at < words.size(); ++at) {
        if (at % GROUP == 0) continue;
        uint32_t kind = kind_of(words[at]);
        leaves |= kind == EXIT;
        if (jumps(kind) && (landing(words, at) <= WORD || landing(words, at) >= (int64_t)(words.size() * WORD))) return false;
    }
    return leaves;
}

inline uint32_t clocks_after(const Words &words, uint32_t at) { return words[at / GROUP * GROUP] >> 21 * (at % GROUP - 1) & 15; }

inline bool reads(uint64_t word, uint32_t predicate) {
    uint32_t kind = kind_of(word);
    if (!among(kind, RETURN_MARKS) && predicate_at(word, 16) == predicate) return true;
    if ((sets(word) || selects(word)) && predicate_at(word, 39) == predicate) return true;
    return kind == SET_PREDICATES && (predicate_at(word, 12) == predicate || predicate_at(word, 29) == predicate);
}

inline bool writes(uint64_t word, uint32_t predicate) { return sets(word) && condition_of(word) == ALWAYS && (predicate_at(word, 0) == predicate || predicate_at(word, 3) == predicate); }

inline std::vector<uint32_t> next_of(const Words &words, uint32_t at) {
    auto command = [](uint32_t place) { return place + (place % GROUP == 0); };
    uint32_t kind = kind_of(words[at]);
    bool always = condition_of(words[at]) == ALWAYS;
    std::vector<uint32_t> next;
    if (kind == BRANCH) next.push_back(command((uint32_t)(landing(words, at) / WORD)));
    if (!always || (kind != BRANCH && kind != EXIT)) next.push_back(command(at + 1));
    return next;
}

inline bool read_early(const Words &words, uint32_t from, uint32_t predicate) {
    std::vector<std::pair<uint32_t, uint32_t>> waiting = {{from, clocks_after(words, from)}};
    std::set<uint32_t> seen;
    while (!waiting.empty()) {
        auto [at, clocks] = waiting.back();
        waiting.pop_back();
        if (clocks >= PREDICATE_CLOCKS) continue;
        for (uint32_t next : next_of(words, at)) {
            if (next >= words.size() || !seen.insert(next).second) continue;
            if (reads(words[next], predicate)) return true;
            if (!writes(words[next], predicate)) waiting.push_back({next, clocks + clocks_after(words, next)});
        }
    }
    return false;
}

inline bool waits_enough(const Words &words) {
    for (uint32_t at = 0; at < words.size(); ++at) {
        if (at % GROUP == 0 || !sets(words[at])) continue;
        for (uint32_t bit : {0u, 3u})
            if (uint32_t predicate = predicate_at(words[at], bit); predicate != NO_PREDICATE && read_early(words, at, predicate)) return false;
    }
    return true;
}

inline std::string problem_of(const std::vector<uint8_t> &dksh) {
    const Words words = words_of(dksh);
    if (!ends(words)) return "the GPU would never leave it, the compiler lost its end";
    if (!waits_enough(words)) return "it reads a predicate before the GPU has written it";
    if (const auto problem = wait_check::problem_of(wait_check::commands_of(dksh))) return std::string(problem->what) + ", command " + std::to_string(problem->at);
    return "";
}

}
