#pragma once

#include <string.h>
#include <unordered_map>

#include "../pm4/numbers.h"
#include "gcn_recompiler.h"

static inline gcn_sw_stage catalog_stage(gcn_hw_stage stage) { return stage == GCN_HW_CS ? GCN_SW_COMPUTE : stage == GCN_HW_PS ? GCN_SW_FRAGMENT : GCN_SW_VERTEX; }

enum { CATALOG_WORDS = 64, CATALOG_TAIL = 1024, CATALOG_HEADED = 0xBEEB03FF, CATALOG_END = 0xBF810000 };

static inline u64 catalog_mix(u64 hash, u64 value) {
    hash = (hash ^ value) * 0x9E3779B97F4A7C15ull;
    return hash ^ hash >> 29;
}

struct CatalogName {
    u64 name, whole, footer;
};

static inline u64 catalog_step(u64 hash, u32 word) { return (hash ^ word) * 0x100000001B3ull; }

static inline u64 catalog_start(const u32 *words) {
    u64 hash = 0xCBF29CE484222325ull;
    for (u32 k = 0; k < CATALOG_WORDS; ++k) {
        hash = catalog_step(hash, words[k]);
        if (words[k] == CATALOG_END) break;
    }
    return hash;
}

static inline u64 catalog_footer(u64 code, u32 size, gcn_read_guest_fn read, void *context) {
    char mark[8];
    for (u64 at = code + size; at < code + size + CATALOG_TAIL; at += 4)
        if (read(context, at, mark, sizeof mark) && !memcmp(mark, "OrbShdr", 7)) return at;
    return 0;
}

static inline CatalogName catalog_name(u64 code, gcn_read_guest_fn read, void *context) {
    u32 words[CATALOG_WORDS] = {}, size;
    u64 known;
    for (u32 k = 0; k < CATALOG_WORDS && read(context, code + 4 * k, &words[k], 4); ++k)
        if (words[k] == CATALOG_END) break;
    CatalogName name = {catalog_start(words), 0, 0};
    name.whole = name.name;
    if (!gcn_find_binary_info(read, context, code, &size, &known)) return name;
    name.footer = catalog_footer(code, size, read, context);
    if (words[0] == CATALOG_HEADED) {
        name.name = name.whole = known;
        return name;
    }
    name.whole = 0xCBF29CE484222325ull;
    for (u32 at = 0; at < size; at += 4) {
        if (!read(context, code + at, words, 4)) {
            name.whole = 0;
            return name;
        }
        name.whole = catalog_step(name.whole, words[0]);
    }
    return name;
}

struct CatalogPlaces {
    std::unordered_map<u64, u64> footers;

    static u64 start(u64 code, u32 stage) { return catalog_mix(catalog_start((const u32 *)code) ^ stage, code); }

    u64 look(u64 code, u32 stage, gcn_read_guest_fn read) const {
        u64 look = start(code, stage), signature[2];
        auto footer = footers.find(look);
        if (footer == footers.end() || !read(nullptr, footer->second + 8, signature, sizeof signature)) return look;
        return catalog_mix(catalog_mix(look, signature[0]), signature[1]);
    }

    CatalogName learn(u64 code, u32 stage, gcn_read_guest_fn read) {
        CatalogName name = catalog_name(code, read, nullptr);
        if (name.footer) footers[start(code, stage)] = name.footer;
        return name;
    }
};

static inline bool catalog_simple(const gcn_shader *const *list, size_t count) {
    gcn_shader_info info;
    gcn_shader_get_info(list[0], &info);
    if (info.num_image_tables || info.num_fmasks || info.has_fetch_shader) return false;
    for (size_t k = 1; k < count; ++k)
        if (!gcn_shader_same_resource_layout(list[0], list[k])) return false;
    return true;
}

static inline u64 catalog_key(const gcn_shader *shader, const gcn_shader_info *info, const u32 *flat, const u32 *user, u64 code, const gcn_runtime_info *runtime, gcn_read_guest_fn read) {
    u64 hash = 0xCBF29CE484222325ull;
    u32 words[16];
    const u64 *state = (const u64 *)runtime;
    for (size_t k = 0; k < sizeof *runtime / 8; ++k) hash = catalog_mix(hash, state[k]);
    if (info->fetch_shader_inlined) {
        u32 pair = info->fetch_shader_sgpr_base;
        u64 fetch = user[pair] | (u64)user[pair + 1] << 32;
        hash = catalog_mix(hash, fetch);
        if (read(NULL, fetch & ~3ull, words, sizeof words))
            for (u32 k = 0; k < 8; ++k) hash = catalog_mix(hash, words[2 * k] | (u64)words[2 * k + 1] << 32);
    }
    for (u32 k = 0; k < info->num_buffers; ++k) {
        bool valid = gcn_shader_fetch_buffer_sharp(shader, k, flat, code, words);
        hash = catalog_mix(hash, valid ? (u64)words[3] << 32 | (words[1] & 0xFFFF0000u) | (words[0] & 3) << 1 | 1 : 0);
    }
    for (u32 k = 0; k < info->num_images; ++k) {
        bool valid = gcn_shader_fetch_image_sharp(shader, k, flat, words);
        hash = catalog_mix(hash, valid ? (u64)words[3] << 32 | (words[1] & 0xFFF00000u) | 1 : 0);
    }
    for (u32 k = 0; k < info->num_samplers; ++k) {
        bool valid = gcn_shader_fetch_sampler_sharp(shader, k, flat, words);
        hash = catalog_mix(hash, valid ? words[0] | (u64)words[1] << 32 : 0);
        hash = catalog_mix(hash, valid ? words[2] | (u64)words[3] << 32 : 1);
    }
    return hash;
}
