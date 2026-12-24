#pragma once

#include "../pm4/numbers.h"

typedef struct {
    u64 hash;
    u32 word, before, after;
} ShaderEdit;

#ifdef __cplusplus
extern "C" {
#endif
extern const ShaderEdit shader_edits[];
extern const u32 shader_edit_count;
#ifdef __cplusplus
}
#endif

static inline bool shader_edit(u64 hash, u64 code, u64 at, void *out, u64 size) {
    bool expected = true;
    for (const ShaderEdit *edit = shader_edits; edit < shader_edits + shader_edit_count; ++edit) {
        u64 from = code + 4ull * edit->word;
        if (edit->hash != hash || from < at || from + 4 > at + size) continue;
        u32 *word = (u32 *)((u8 *)out + (from - at));
        if (*word == edit->before) *word = edit->after;
        else expected = false;
    }
    return expected;
}
