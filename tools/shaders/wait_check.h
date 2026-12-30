#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <bitset>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace wait_check {

constexpr uint32_t COMPUTE = 5, GRAPHICS_HEADER = 80, WORD = 8, GROUP = 4, COUNTERS = 6, NO_COUNTER = 7;
constexpr uint32_t REGISTERS = 256, ZERO = 255, PREDICATES = 8, TRUE = 7, PLACES = REGISTERS + PREDICATES;
constexpr uint32_t RESULT_CLOCKS = 6, PREDICATE_CLOCKS = 13, ACTIVE_CLOCKS = 2, CONTROL_BITS = 21, MOST_HELD = 63;

using Places = std::bitset<PLACES>;

enum class Form : uint8_t {
    PLAIN, SETS_PREDICATES, PREDICATE_TO_REGISTER, WIDE_LOAD, WIDE_STORE, ATTRIBUTE_LOAD, ATTRIBUTE_STORE, ATTRIBUTE_PLACE, SHUFFLE, PIXEL, VOTES, ATOMIC, SWAP, REDUCE, CACHE,
    IMAGE_LOAD, IMAGE_STORE, IMAGE_ATOMIC, IMAGE_SWAP, SAMPLE, SAMPLE_HANDLE, FETCH, FETCH_HANDLE, GATHER, GATHER_HANDLE, GRADIENT, GRADIENT_HANDLE, LEVEL, LEVEL_HANDLE, SIZE, SIZE_HANDLE,
    SHORT_SAMPLE, SHORT_FETCH, SHORT_GATHER, FLOW, BARRIER,
};
enum : uint8_t { D = 1, A = 2, B = 4, C = 8, D_READ = 16, LATE = 32, CHOOSES = 64 };

struct Kind {
    uint16_t mask, value;
    Form form;
    uint8_t parts;
};

constexpr Kind KINDS[] = {
    {0xFFF8, 0x5C00, Form::PLAIN, D | A | B}, {0xFFF8, 0x4C00, Form::PLAIN, D | A}, {0xFEF8, 0x3800, Form::PLAIN, D | A},
    {0xFFF8, 0x5C08, Form::PLAIN, D | B | LATE}, {0xFFF8, 0x4C08, Form::PLAIN, D | LATE}, {0xFEF8, 0x3808, Form::PLAIN, D | LATE},
    {0xFFF8, 0x5C10, Form::PLAIN, D | A | B}, {0xFFF8, 0x4C10, Form::PLAIN, D | A}, {0xFEF8, 0x3810, Form::PLAIN, D | A},
    {0xFFF8, 0x5C18, Form::PLAIN, D | A | B}, {0xFFF8, 0x4C18, Form::PLAIN, D | A}, {0xFEF8, 0x3818, Form::PLAIN, D | A},
    {0xFFF8, 0x5C20, Form::PLAIN, D | A | B | CHOOSES}, {0xFFF8, 0x4C20, Form::PLAIN, D | A | CHOOSES}, {0xFEF8, 0x3820, Form::PLAIN, D | A | CHOOSES},
    {0xFFF8, 0x5C28, Form::PLAIN, D | A | B}, {0xFFF8, 0x4C28, Form::PLAIN, D | A}, {0xFEF8, 0x3828, Form::PLAIN, D | A},
    {0xFFF8, 0x5C30, Form::PLAIN, D | B | LATE}, {0xFFF8, 0x4C30, Form::PLAIN, D | LATE}, {0xFEF8, 0x3830, Form::PLAIN, D | LATE},
    {0xFFF8, 0x5C38, Form::PLAIN, D | A | B | LATE}, {0xFFF8, 0x4C38, Form::PLAIN, D | A | LATE}, {0xFEF8, 0x3838, Form::PLAIN, D | A | LATE},
    {0xFFF8, 0x5C40, Form::PLAIN, D | A | B}, {0xFFF8, 0x4C40, Form::PLAIN, D | A}, {0xFEF8, 0x3840, Form::PLAIN, D | A},
    {0xFFF8, 0x5C48, Form::PLAIN, D | A | B}, {0xFFF8, 0x4C48, Form::PLAIN, D | A}, {0xFEF8, 0x3848, Form::PLAIN, D | A},
    {0xFFF8, 0x5C58, Form::PLAIN, D | A | B}, {0xFFF8, 0x4C58, Form::PLAIN, D | A}, {0xFEF8, 0x3858, Form::PLAIN, D | A},
    {0xFFF8, 0x5C60, Form::PLAIN, D | A | B | CHOOSES}, {0xFFF8, 0x4C60, Form::PLAIN, D | A | CHOOSES}, {0xFEF8, 0x3860, Form::PLAIN, D | A | CHOOSES},
    {0xFFF8, 0x5C68, Form::PLAIN, D | A | B}, {0xFFF8, 0x4C68, Form::PLAIN, D | A}, {0xFEF8, 0x3868, Form::PLAIN, D | A},
    {0xFFF8, 0x5C90, Form::PLAIN, D | B}, {0xFFF8, 0x4C90, Form::PLAIN, D}, {0xFEF8, 0x3890, Form::PLAIN, D},
    {0xFFF8, 0x5C98, Form::PLAIN, D | B}, {0xFFF8, 0x4C98, Form::PLAIN, D}, {0xFEF8, 0x3898, Form::PLAIN, D},
    {0xFFF8, 0x5CA0, Form::PLAIN, D | A | B | CHOOSES}, {0xFFF8, 0x4CA0, Form::PLAIN, D | A | CHOOSES}, {0xFEF8, 0x38A0, Form::PLAIN, D | A | CHOOSES},
    {0xFFF8, 0x5CA8, Form::PLAIN, D | B | LATE}, {0xFFF8, 0x4CA8, Form::PLAIN, D | LATE}, {0xFEF8, 0x38A8, Form::PLAIN, D | LATE},
    {0xFFF8, 0x5CB0, Form::PLAIN, D | B | LATE}, {0xFFF8, 0x4CB0, Form::PLAIN, D | LATE}, {0xFEF8, 0x38B0, Form::PLAIN, D | LATE},
    {0xFFF8, 0x5CB8, Form::PLAIN, D | B | LATE}, {0xFFF8, 0x4CB8, Form::PLAIN, D | LATE}, {0xFEF8, 0x38B8, Form::PLAIN, D | LATE},
    {0xFFF8, 0x5CE0, Form::PLAIN, D | B | LATE}, {0xFFF8, 0x4CE0, Form::PLAIN, D | LATE}, {0xFEF8, 0x38E0, Form::PLAIN, D | LATE},
    {0xFF80, 0x5980, Form::PLAIN, D | A | B | C}, {0xFF80, 0x4980, Form::PLAIN, D | A | C}, {0xFF80, 0x5180, Form::PLAIN, D | A | C}, {0xFE80, 0x3280, Form::PLAIN, D | A | C},
    {0xFF00, 0x5800, Form::PLAIN, D | A | B | CHOOSES}, {0xFF00, 0x4800, Form::PLAIN, D | A | CHOOSES}, {0xFE00, 0x3000, Form::PLAIN, D | A | CHOOSES},
    {0xFFF0, 0x5B50, Form::PLAIN, D | A | B | CHOOSES}, {0xFFF0, 0x4B50, Form::PLAIN, D | A | CHOOSES}, {0xFEF0, 0x3650, Form::PLAIN, D | A | CHOOSES},
    {0xFFF0, 0x5BB0, Form::SETS_PREDICATES, A | B}, {0xFFF0, 0x4BB0, Form::SETS_PREDICATES, A}, {0xFEF0, 0x36B0, Form::SETS_PREDICATES, A},
    {0xFFF0, 0x5B60, Form::SETS_PREDICATES, A | B}, {0xFFF0, 0x4B60, Form::SETS_PREDICATES, A}, {0xFEF0, 0x3660, Form::SETS_PREDICATES, A},
    {0xFFF0, 0x5BA0, Form::PLAIN, D | A | B | C}, {0xFFF0, 0x4BA0, Form::PLAIN, D | A | C}, {0xFFF0, 0x53A0, Form::PLAIN, D | A | C}, {0xFEF0, 0x36A0, Form::PLAIN, D | A | C},
    {0xFFF0, 0x5B40, Form::PLAIN, D | A | B | C}, {0xFFF0, 0x4B40, Form::PLAIN, D | A | C}, {0xFFF0, 0x5340, Form::PLAIN, D | A | C}, {0xFEF0, 0x3640, Form::PLAIN, D | A | C},
    {0xFFF8, 0x5BC0, Form::PLAIN, D | A | B | C}, {0xFFF8, 0x4BC0, Form::PLAIN, D | A | C}, {0xFFF8, 0x53C0, Form::PLAIN, D | A | C}, {0xFEF8, 0x36C0, Form::PLAIN, D | A | C},
    {0xFFF8, 0x5BF0, Form::PLAIN, D | A | B | C}, {0xFFF8, 0x4BF0, Form::PLAIN, D | A | C}, {0xFFF8, 0x53F0, Form::PLAIN, D | A | C}, {0xFEF8, 0x36F0, Form::PLAIN, D | A | C},
    {0xFFF8, 0x5CF8, Form::PLAIN, D | A | B | C}, {0xFEF8, 0x38F8, Form::PLAIN, D | A | C}, {0xFFF8, 0x5BF8, Form::PLAIN, D | A | B | C}, {0xFEF8, 0x36F8, Form::PLAIN, D | A | C},
    {0xFFC0, 0x5B00, Form::PLAIN, D | A | B | C}, {0xFE00, 0x4E00, Form::PLAIN, D | A | C}, {0xFF80, 0x5100, Form::PLAIN, D | A | C}, {0xFEC0, 0x3600, Form::PLAIN, D | A | C},
    {0xFF80, 0x5A00, Form::PLAIN, D | A | B | C | LATE}, {0xFF80, 0x4A00, Form::PLAIN, D | A | C | LATE}, {0xFF80, 0x5200, Form::PLAIN, D | A | C | LATE}, {0xFE80, 0x3400, Form::PLAIN, D | A | C | LATE},
    {0xFFF0, 0x0100, Form::PLAIN, D}, {0xFC00, 0x0400, Form::PLAIN, D | A}, {0xFE00, 0x1C00, Form::PLAIN, D | A}, {0xFC00, 0x0800, Form::PLAIN, D | A},
    {0xFF00, 0x1E00, Form::PLAIN, D | A}, {0xFF00, 0x1F00, Form::PLAIN, D | A | LATE}, {0xFC00, 0x0C00, Form::PLAIN, D | A | D_READ},
    {0xFFF8, 0x5080, Form::PLAIN, D | A | LATE}, {0xFFF8, 0x5088, Form::PREDICATE_TO_REGISTER, D}, {0xFFF8, 0x5090, Form::SETS_PREDICATES, 0},
    {0xFFF8, 0x50C8, Form::PLAIN, D}, {0xFFF8, 0xF0C8, Form::PLAIN, D | LATE}, {0xFFF8, 0x50F8, Form::PLAIN, D | A | B}, {0xFFF8, 0x50D8, Form::VOTES, D},
    {0xFFF8, 0x5D00, Form::PLAIN, D | A | B | C}, {0xFFF8, 0x5D08, Form::PLAIN, D | A | B}, {0xFFF8, 0x5D10, Form::PLAIN, D | A | B}, {0xFFF8, 0x5D18, Form::PLAIN, D | A | B | CHOOSES},
    {0xFFF8, 0xEF10, Form::SHUFFLE, D | A | LATE}, {0xFFF8, 0xEFE8, Form::PIXEL, D | A | LATE}, {0xFFF8, 0xEFA0, Form::ATTRIBUTE_PLACE, D | A | LATE}, {0xFFF8, 0xEFD0, Form::PLAIN, D | A | LATE},
    {0xFFF8, 0xEF90, Form::WIDE_LOAD, LATE}, {0xFFF8, 0xEF40, Form::WIDE_LOAD, LATE}, {0xFFF8, 0xEF48, Form::WIDE_LOAD, LATE}, {0xFFF8, 0xEED0, Form::WIDE_LOAD, LATE},
    {0xFFF8, 0xEF50, Form::WIDE_STORE, LATE}, {0xFFF8, 0xEF58, Form::WIDE_STORE, LATE}, {0xFFF8, 0xEED8, Form::WIDE_STORE, LATE},
    {0xFFF8, 0xEFD8, Form::ATTRIBUTE_LOAD, LATE}, {0xFFF8, 0xEFF0, Form::ATTRIBUTE_STORE, LATE}, {0xFF00, 0xE000, Form::PLAIN, D | A | B | C | LATE},
    {0xFFF0, 0xFBE0, Form::PLAIN, D | A | B | LATE}, {0xFEF0, 0xF6E0, Form::PLAIN, D | A | LATE}, {0xFFF0, 0xEBE0, Form::PLAIN, D | A | LATE},
    {0xFF00, 0xED00, Form::ATOMIC, LATE}, {0xFF00, 0xEC00, Form::ATOMIC, LATE}, {0xFFF0, 0xEEF0, Form::SWAP, LATE}, {0xFFE0, 0xEE40, Form::SWAP, LATE}, {0xFFF8, 0xEBF8, Form::REDUCE, LATE},
    {0xFFE0, 0xEF60, Form::CACHE, 0}, {0xFFE0, 0xEF80, Form::CACHE, 0},
    {0xFFE0, 0xEB00, Form::IMAGE_LOAD, LATE}, {0xFFE0, 0xEB20, Form::IMAGE_STORE, LATE}, {0xFFE0, 0xEA60, Form::IMAGE_ATOMIC, LATE}, {0xFFE0, 0xEAC0, Form::IMAGE_SWAP, LATE},
    {0xF838, 0xC038, Form::SAMPLE, LATE}, {0xFF38, 0xDEB8, Form::SAMPLE_HANDLE, LATE}, {0xFF38, 0xDC38, Form::FETCH, LATE}, {0xFF38, 0xDD38, Form::FETCH_HANDLE, LATE},
    {0xFC38, 0xC838, Form::GATHER, LATE}, {0xFFF8, 0xDEF8, Form::GATHER_HANDLE, LATE}, {0xFFF8, 0xDE38, Form::GRADIENT, LATE}, {0xFFF8, 0xDE78, Form::GRADIENT_HANDLE, LATE},
    {0xFFF8, 0xDF58, Form::LEVEL, LATE}, {0xFFF8, 0xDF60, Form::LEVEL_HANDLE, LATE}, {0xFFF8, 0xDF48, Form::SIZE, LATE}, {0xFFF8, 0xDF50, Form::SIZE_HANDLE, LATE},
    {0xF600, 0xD000, Form::SHORT_SAMPLE, LATE}, {0xF600, 0xD200, Form::SHORT_FETCH, LATE}, {0xFF40, 0xDF00, Form::SHORT_GATHER, LATE},
    {0xFFF0, 0xE240, Form::FLOW, 0}, {0xFFF0, 0xE270, Form::FLOW, 0}, {0xFFF0, 0xE290, Form::FLOW, 0}, {0xFFF0, 0xE2A0, Form::FLOW, 0}, {0xFFF0, 0xE2B0, Form::FLOW, 0},
    {0xFFF0, 0xE300, Form::FLOW, 0}, {0xFFF0, 0xE320, Form::FLOW, 0}, {0xFFF0, 0xE330, Form::FLOW, 0}, {0xFFF0, 0xE340, Form::FLOW, 0}, {0xFFF0, 0xE350, Form::FLOW, 0},
    {0xFFF0, 0xE370, Form::FLOW, 0}, {0xFFF0, 0xE380, Form::FLOW, 0}, {0xFFF8, 0xF0F8, Form::FLOW, 0}, {0xFFF8, 0xF0A8, Form::BARRIER, 0}, {0xFFF8, 0xEF98, Form::FLOW, 0}, {0xFFF8, 0x50B0, Form::FLOW, 0},
};

constexpr uint16_t BRANCH = 0xE240, PRE_RETURN = 0xE270, PRE_SYNC = 0xE290, PRE_BREAK = 0xE2A0, PRE_CONTINUE = 0xE2B0, EXIT = 0xE300, RETURN = 0xE320, BREAK = 0xE340, CONTINUE = 0xE350, SYNC = 0xF0F0;

struct Touch {
    Places reads, writes;
    bool known = false, late = false;
};

struct Command {
    uint64_t word;
    uint32_t control;
    Touch touch;
    uint32_t clocks() const { return control & 15; }
    uint32_t written() const { return control >> 5 & 7; }
    uint32_t read() const { return control >> 8 & 7; }
    uint32_t waits() const { return control >> 11 & 63; }
    uint16_t flow() const { return word >> 48 & 0xFFF0; }
    bool always() const { return (word >> 16 & 15) == TRUE; }
};

inline uint32_t bits(uint64_t word, uint32_t at, uint32_t size) { return (uint32_t)(word >> at & ((1ull << size) - 1)); }

inline void add(Places &places, uint32_t first, uint32_t count = 1) {
    for (uint32_t k = first; first != ZERO && k < first + count && k < ZERO; ++k) places.set(k);
}
inline void add_predicate(Places &places, uint32_t predicate) {
    if (predicate != TRUE) places.set(REGISTERS + predicate);
}

inline const Kind *kind_of(uint64_t word) {
    const Kind *best = nullptr;
    for (const Kind &kind : KINDS)
        if ((uint16_t)(word >> 48 & kind.mask) == kind.value && (!best || std::popcount(kind.mask) > std::popcount(best->mask))) best = &kind;
    return best;
}

inline uint32_t memory_registers(uint32_t size) { return size == 5 ? 2 : size == 6 ? 4 : 1; }
inline uint32_t atomic_registers(uint32_t type) { return type == 2 || type == 5 ? 2 : type == 4 ? 4 : 1; }
inline uint32_t picture_coordinates(uint64_t word) { return std::min(bits(word, 29, 2) + 1, 3u) + bits(word, 28, 1); }
inline uint32_t surface_coordinates(uint32_t target) { return target >= 8 ? 3 : target >= 4 ? 2 : 1; }

inline void touch_picture(uint64_t word, uint32_t first, uint32_t second, Touch &touch) {
    add(touch.writes, bits(word, 0, 8), std::popcount(bits(word, 31, 4)));
    add(touch.reads, bits(word, 8, 8), first);
    if (second) add(touch.reads, bits(word, 20, 8), second);
}

inline void touch_short(uint64_t word, uint32_t first, uint32_t second, uint32_t parts, bool halves, Touch &touch) {
    const uint32_t pair = halves ? 1 : 2;
    add(touch.writes, bits(word, 0, 8), std::min((parts + (halves ? 1 : 0)) / (halves ? 2 : 1), pair));
    if (parts > 2) add(touch.writes, bits(word, 28, 8), halves ? 1 : parts - 2);
    add(touch.reads, bits(word, 8, 8), first);
    if (second) add(touch.reads, bits(word, 20, 8), second);
}

inline uint32_t short_parts(uint64_t word) {
    const uint32_t mask = bits(word, 50, 3);
    return bits(word, 28, 8) == ZERO ? 1 + (mask > 3) : 3 + (mask > 3);
}

inline Touch touch_of(uint64_t word) {
    constexpr std::array<std::array<uint8_t, 2>, 16> SAMPLES = {{{1, 0}, {1, 1}, {1, 1}, {2, 1}, {2, 1}, {2, 2}, {2, 1}, {2, 1}, {2, 1}, {2, 2}, {2, 1}, {2, 1}, {2, 1}, {2, 2}, {4, 4}, {4, 4}}};
    constexpr std::array<std::array<uint8_t, 2>, 16> FETCHES = {{{1, 0}, {1, 1}, {1, 1}, {4, 4}, {2, 1}, {2, 1}, {2, 1}, {2, 1}, {1, 2}, {4, 4}, {4, 4}, {4, 4}, {2, 2}, {4, 4}, {4, 4}, {4, 4}}};
    Touch touch;
    const Kind *kind = kind_of(word);
    if (!kind) return touch;
    touch.known = true;
    touch.late = kind->parts & LATE;
    const uint32_t d = bits(word, 0, 8), a = bits(word, 8, 8), b = bits(word, 20, 8), c = bits(word, 39, 8);
    const uint16_t flow = word >> 48 & 0xFFF0;
    if (flow != PRE_SYNC && flow != PRE_BREAK && flow != PRE_CONTINUE && flow != PRE_RETURN && flow != 0xE370 && flow != 0xE380) add_predicate(touch.reads, bits(word, 16, 3));
    if (kind->parts & D) add(touch.writes, d);
    if (kind->parts & D_READ) add(touch.reads, d);
    if (kind->parts & A) add(touch.reads, a);
    if (kind->parts & B) add(touch.reads, b);
    if (kind->parts & C) add(touch.reads, c);
    if (kind->parts & CHOOSES) add_predicate(touch.reads, bits(word, 39, 3));
    const uint32_t memory = memory_registers(bits(word, 48, 3)), long_address = (word >> 48 & 0xFFF0) == 0xEED0 ? 1 + bits(word, 45, 1) : 1, vector = 1 + bits(word, 47, 2);
    switch (kind->form) {
    case Form::PLAIN: case Form::FLOW: break;
    case Form::SETS_PREDICATES:
        add_predicate(touch.writes, bits(word, 0, 3)), add_predicate(touch.writes, bits(word, 3, 3)), add_predicate(touch.reads, bits(word, 39, 3));
        if (kind->value == 0x5090) add_predicate(touch.reads, bits(word, 12, 3)), add_predicate(touch.reads, bits(word, 29, 3));
        break;
    case Form::PREDICATE_TO_REGISTER: add_predicate(touch.reads, bits(word, 12, 3)), add_predicate(touch.reads, bits(word, 29, 3)), add_predicate(touch.reads, bits(word, 39, 3)); break;
    case Form::WIDE_LOAD: add(touch.writes, d, memory), add(touch.reads, a, long_address); break;
    case Form::WIDE_STORE: add(touch.reads, d, memory), add(touch.reads, a, long_address); break;
    case Form::ATTRIBUTE_LOAD: add(touch.writes, d, vector), add(touch.reads, a), add(touch.reads, c); break;
    case Form::ATTRIBUTE_STORE: add(touch.reads, d, vector), add(touch.reads, a), add(touch.reads, c); break;
    case Form::ATTRIBUTE_PLACE: add(touch.writes, d, vector), add_predicate(touch.writes, bits(word, 44, 3)); break;
    case Form::SHUFFLE:
        if (!bits(word, 28, 1)) add(touch.reads, b);
        if (!bits(word, 29, 1)) add(touch.reads, c);
        add_predicate(touch.writes, bits(word, 48, 3));
        break;
    case Form::PIXEL: add_predicate(touch.writes, bits(word, 45, 3)); break;
    case Form::VOTES: add_predicate(touch.writes, bits(word, 45, 3)), add_predicate(touch.reads, bits(word, 39, 3)); break;
    case Form::ATOMIC: {
        const bool shared = kind->value == 0xEC00;
        const uint32_t type = shared ? bits(word, 28, 2) : bits(word, 49, 3), count = shared ? 1 + (type > 1) : atomic_registers(type);
        add(touch.writes, d, count), add(touch.reads, b, count), add(touch.reads, a, shared ? 1 : 1 + bits(word, 48, 1));
        break;
    }
    case Form::SWAP: {
        const bool shared = kind->value == 0xEE40;
        const uint32_t count = 1 + (shared ? bits(word, 52, 1) : bits(word, 49, 3) == 1);
        add(touch.writes, d, count), add(touch.reads, b, count * 2), add(touch.reads, a, shared ? 1 : 1 + bits(word, 48, 1));
        break;
    }
    case Form::REDUCE: add(touch.reads, d, atomic_registers(bits(word, 20, 3))), add(touch.reads, a, 1 + bits(word, 48, 1)); break;
    case Form::CACHE: add(touch.reads, a, 1 + bits(word, 52, 1)); break;
    case Form::IMAGE_LOAD: case Form::IMAGE_STORE: case Form::IMAGE_ATOMIC: case Form::IMAGE_SWAP:
        add(touch.reads, a, surface_coordinates(bits(word, 32, 4)));
        if (!bits(word, 51, 1)) add(touch.reads, c);
        if (kind->form == Form::IMAGE_LOAD) add(touch.writes, d, bits(word, 52, 1) ? memory_registers(bits(word, 20, 3)) : std::popcount(bits(word, 20, 4)));
        if (kind->form == Form::IMAGE_STORE) add(touch.reads, d, std::popcount(bits(word, 20, 4)));
        if (kind->form == Form::IMAGE_ATOMIC) add(touch.writes, d), add(touch.reads, b);
        if (kind->form == Form::IMAGE_SWAP) add(touch.writes, d), add(touch.reads, b, 2);
        break;
    case Form::SAMPLE: touch_picture(word, picture_coordinates(word), (bits(word, 55, 2) > 1) + bits(word, 54, 1) + bits(word, 50, 1), touch); break;
    case Form::SAMPLE_HANDLE: touch_picture(word, picture_coordinates(word), 1 + (bits(word, 37, 2) > 1) + bits(word, 36, 1) + bits(word, 50, 1), touch); break;
    case Form::FETCH: touch_picture(word, picture_coordinates(word), bits(word, 55, 1) + bits(word, 35, 1) + bits(word, 50, 1), touch); break;
    case Form::FETCH_HANDLE: touch_picture(word, picture_coordinates(word), 1 + bits(word, 55, 1) + bits(word, 35, 1) + bits(word, 50, 1), touch); break;
    case Form::GATHER: touch_picture(word, picture_coordinates(word), 2 * bits(word, 55, 1) + bits(word, 54, 1) + bits(word, 50, 1), touch); break;
    case Form::GATHER_HANDLE: touch_picture(word, picture_coordinates(word), 1 + 2 * bits(word, 37, 1) + bits(word, 36, 1) + bits(word, 50, 1), touch); break;
    case Form::GRADIENT: touch_picture(word, picture_coordinates(word) + (bits(word, 35, 1) && !bits(word, 28, 1)), 2 * (bits(word, 29, 2) + 1), touch); break;
    case Form::GRADIENT_HANDLE: touch_picture(word, 1 + picture_coordinates(word) + (bits(word, 35, 1) && !bits(word, 28, 1)), 2 * (bits(word, 29, 2) + 1), touch); break;
    case Form::LEVEL: touch_picture(word, picture_coordinates(word), 0, touch); break;
    case Form::LEVEL_HANDLE: touch_picture(word, picture_coordinates(word), 1, touch); break;
    case Form::SIZE: touch_picture(word, 2, 0, touch); break;
    case Form::SIZE_HANDLE: touch_picture(word, 2, 0, touch); break;
    case Form::SHORT_SAMPLE: touch_short(word, SAMPLES[bits(word, 53, 4)][0], SAMPLES[bits(word, 53, 4)][1], short_parts(word), !bits(word, 59, 1), touch); break;
    case Form::SHORT_FETCH: touch_short(word, FETCHES[bits(word, 53, 4)][0], FETCHES[bits(word, 53, 4)][1], short_parts(word), !bits(word, 59, 1), touch); break;
    case Form::SHORT_GATHER: touch_short(word, bits(word, 50, 1) + bits(word, 51, 1) ? 2 : 1, bits(word, 50, 1) + bits(word, 51, 1) > 1 ? 2 : 1, 4, bits(word, 55, 1), touch); break;
    case Form::BARRIER:
        if (!bits(word, 43, 1)) add(touch.reads, a);
        if (!bits(word, 44, 1)) add(touch.reads, b);
        add_predicate(touch.reads, bits(word, 39, 3));
        break;
    }
    return touch;
}

inline std::vector<Command> commands_of(const std::vector<uint8_t> &dksh) {
    uint32_t head[6], program[5];
    memcpy(head, dksh.data(), sizeof head);
    memcpy(program, &dksh[head[4]], sizeof program);
    const uint32_t first = head[2] + program[1] + (program[0] == COMPUTE ? 0 : GRAPHICS_HEADER), last = head[2] + (program[4] ? program[3] : head[3]);
    std::vector<Command> commands;
    for (uint32_t at = first; at + GROUP * WORD <= last; at += GROUP * WORD) {
        uint64_t group[GROUP];
        memcpy(group, &dksh[at], sizeof group);
        for (uint32_t k = 1; k < GROUP; ++k) {
            const uint32_t control = (uint32_t)(group[0] >> CONTROL_BITS * (k - 1) & ((1u << CONTROL_BITS) - 1));
            const bool closes = (group[k] >> 48 & 0xFFF0) == BRANCH && (bits(group[k], 20, 24) == 0xFFFFF8 || bits(group[k], 20, 24) == 0xFFFFF0);
            if (closes) return commands;
            commands.push_back({group[k], control, touch_of(group[k])});
        }
    }
    return commands;
}

inline uint32_t landing(uint64_t word, uint32_t at) {
    const uint32_t place = at / 3 * GROUP + at % 3 + 1;
    const int64_t to = (int64_t)(place + 1) + (((int64_t)(word << 20) >> 40) / WORD);
    return (uint32_t)(to / GROUP * 3 + std::max<int64_t>(to % GROUP - 1, 0));
}

struct Return {
    uint16_t kind;
    uint32_t to;
    auto operator<=>(const Return &) const = default;
};

struct State {
    std::array<uint8_t, PLACES> clocks{}, conditions{};
    std::array<Places, COUNTERS> writing, reading;
    std::array<uint32_t, COUNTERS> held{};
    Places unguarded;
    bool seen = false, waiting = false;

    bool join(const State &other) {
        bool changed = !seen;
        for (uint32_t k = 0; k < PLACES; ++k)
            if (other.clocks[k]) {
                const uint8_t condition = !clocks[k] || conditions[k] == other.conditions[k] ? other.conditions[k] : TRUE;
                changed |= other.clocks[k] > clocks[k] || condition != conditions[k];
                clocks[k] = std::max(clocks[k], other.clocks[k]), conditions[k] = condition;
            }
        for (uint32_t k = 0; k < COUNTERS; ++k) {
            changed |= (other.writing[k] & ~writing[k]).any() || (other.reading[k] & ~reading[k]).any();
            changed |= other.held[k] > held[k];
            writing[k] |= other.writing[k], reading[k] |= other.reading[k], held[k] = std::max(held[k], other.held[k]);
        }
        changed |= (other.unguarded & ~unguarded).any();
        unguarded |= other.unguarded;
        seen = true;
        return changed;
    }
};

struct Problem {
    uint32_t at;
    const char *what;
};

inline void enter(std::vector<Return> &returns, Return place) {
    returns.erase(std::find(returns.begin(), returns.end(), place), returns.end());
    returns.push_back(place);
}

inline std::optional<uint32_t> back(std::vector<Return> &returns, uint16_t kind) {
    while (!returns.empty()) {
        const Return last = returns.back();
        returns.pop_back();
        if (last.kind == kind) return last.to;
    }
    return std::nullopt;
}

inline std::optional<Problem> problem_of(const std::vector<Command> &commands) {
    using Place = std::pair<uint32_t, std::vector<Return>>;
    const uint32_t count = (uint32_t)commands.size();
    std::map<Place, State> states;
    std::vector<Place> work = {{0, {}}};
    states[work[0]].seen = true;
    while (!work.empty()) {
        const Place place = work.back();
        const uint32_t at = place.first;
        std::vector<Return> kept_returns = place.second;
        work.pop_back();
        states[place].waiting = false;
        State now = states[place];
        const Command &command = commands[at];
        const Touch &touch = command.touch;
        if (!touch.known) return Problem{at, "a command the check does not know"};
        for (uint32_t k = 0; k < COUNTERS; ++k)
            if (command.waits() >> k & 1) now.writing[k].reset(), now.reading[k].reset(), now.held[k] = 0;
        const Places all = touch.reads | touch.writes;
        for (uint32_t k = 0; k < COUNTERS; ++k) {
            if ((now.writing[k] & all).any()) return Problem{at, "a late result is touched before its counter is waited for"};
            if ((now.reading[k] & touch.writes).any()) return Problem{at, "a source is written over before its late reader has taken it"};
        }
        if ((now.unguarded & touch.writes).any()) return Problem{at, "a source of a late command without a counter is written over"};
        const uint8_t condition = (uint8_t)bits(command.word, 16, 4), other = condition ^ 8;
        for (uint32_t k = 0; k < PLACES; ++k)
            if (now.clocks[k] && touch.reads.test(k) && (condition == TRUE || now.conditions[k] != other)) return Problem{at, "a result is read before its clocks have passed"};
        const uint32_t written = command.written(), read = command.read();
        if (touch.late) {
            const Places kept = touch.reads & ~touch.writes;
            if (touch.writes.any() && written == NO_COUNTER) return Problem{at, "a late result has no counter"};
            if (written != NO_COUNTER) now.writing[written] |= touch.writes;
            if (read != NO_COUNTER) now.reading[read] |= kept;
            else if (written != NO_COUNTER) now.reading[written] |= kept;
            else now.unguarded |= kept;
        }
        for (uint32_t k : {written, read})
            if (k != NO_COUNTER && ++now.held[k] > MOST_HELD) return Problem{at, "more commands on a counter than it can count"};
        const uint32_t passed = std::max(command.clocks(), 1u);
        for (uint32_t k = 0; k < PLACES; ++k) {
            if (touch.writes.test(k)) now.clocks[k] = touch.late ? 0 : k < REGISTERS ? RESULT_CLOCKS : PREDICATE_CLOCKS, now.conditions[k] = condition;
            else if (now.conditions[k] != TRUE && touch.writes.test(REGISTERS + (now.conditions[k] & TRUE))) now.conditions[k] = TRUE;
            now.clocks[k] = now.clocks[k] > passed ? now.clocks[k] - passed : 0;
        }
        std::vector<Place> next;
        const uint16_t flow = command.flow();
        const auto go_back = [&](uint16_t kind) {
            std::vector<Return> returns = kept_returns;
            if (const std::optional<uint32_t> to = back(returns, kind)) next.push_back({*to, returns});
        };
        bool falls = true;
        if (flow == PRE_SYNC || flow == PRE_BREAK || flow == PRE_CONTINUE || flow == PRE_RETURN) enter(kept_returns, {flow, landing(command.word, at)});
        if (flow == BRANCH) next.push_back({landing(command.word, at), kept_returns});
        if (flow == SYNC && (command.word >> 48 & 0xFFF8) == 0xF0F8) go_back(PRE_SYNC);
        if (flow == BREAK) go_back(PRE_BREAK);
        if (flow == CONTINUE) go_back(PRE_CONTINUE);
        if (flow == RETURN) go_back(PRE_RETURN);
        if (flow == BRANCH || flow == EXIT || flow == RETURN || flow == BREAK || flow == CONTINUE || (command.word >> 48 & 0xFFF8) == 0xF0F8) falls = !command.always();
        if (falls) next.push_back({at + 1, kept_returns});
        for (const Place &way : next) {
            const uint32_t to = way.first;
            if (to >= count) return Problem{at, "the program runs out of its code"};
            const uint32_t set = (written == NO_COUNTER ? 0 : 1u << written) | (read == NO_COUNTER ? 0 : 1u << read);
            if (command.clocks() < ACTIVE_CLOCKS && (commands[to].waits() & set)) return Problem{at, "a counter is waited for before it is set"};
            State &then = states[way];
            if (then.join(now) && !then.waiting) then.waiting = true, work.push_back(way);
        }
    }
    return std::nullopt;
}

}
