#pragma once

#include <map>
#include <string.h>
#include <unordered_map>
#include <vector>

#include "gcn_recompiler.h"
#include "render.h"
#include "settings.h"

struct LateRange {
    u64 at, size;
};

bool guest_present(u64 at, u64 size);
const void *guest_latest(u64 at, u64 size);

template <typename Stage>
class Late {
    static constexpr u32 ALONE = 8, MOST_BUFFERS = 10, MOST_BONES = 32, BONE_SIZE = 48, BONE_SHIFT = 22, MANY = 65536;
    static constexpr u64 KEEP = 60, LIFE = 1;

    struct Piece {
        Stage stage;
        u32 groups[4];
        LateRange counts, positions, weights, out;
        std::vector<u8> numbers, loads, moving[SKIN_MOVES];
        u64 key, frame, print, moving_at[SKIN_MOVES];
        u32 tables, moves;
        bool waits, called, dropped;

        u64 end(void) const { return out.at + out.size; }
    };

    std::map<u64, Piece *> pieces;
    std::vector<Piece *> spare, called;
    std::unordered_map<u64, u64> drawn;
    std::unordered_map<u64, u32> copies;
    u64 now = 1, low = ~0ull, high = 0;
    u32 alone = 0;

    static u64 ends(const void *bytes, u64 size) {
        u64 first, last;
        memcpy(&first, bytes, 8);
        memcpy(&last, (const u8 *)bytes + size - 8, 8);
        return first * 0x9E3779B97F4A7C15ull ^ last;
    }

    static u64 print_of(const void *numbers, const Piece &piece) { return ends(numbers, piece.counts.size) * 31 ^ ends((const void *)piece.positions.at, piece.positions.size); }

    static void copy(const LateRange &range, std::vector<u8> *out) { out->assign((const u8 *)range.at, (const u8 *)range.at + range.size); }

    static bool is_calm(const LateRange &range) { return guest_latest(range.at, range.size) == (const void *)range.at; }

    static bool bones_fit(const Piece &piece) {
        const u32 *numbers = (const u32 *)piece.numbers.data(), *loads = (const u32 *)piece.loads.data();
        u64 bones = ~0ull;
        for (u32 k = 0; k < piece.tables; ++k) bones = bones < piece.moving[k].size() / BONE_SIZE ? bones : piece.moving[k].size() / BONE_SIZE;
        for (u64 k = 0; k < piece.numbers.size() / 8; ++k) {
            u32 count = numbers[2 * k], from = numbers[2 * k + 1];
            if (count > MOST_BONES || from + 4ull * count > piece.loads.size()) return false;
            for (u32 n = 0; n < count; ++n)
                if (loads[from / 4 + n] >> BONE_SHIFT >= bones) return false;
        }
        return true;
    }

    static bool hold(Piece &piece) {
        for (const LateRange &range : {piece.counts, piece.positions, piece.weights, piece.out})
            if (!guest_present(range.at, range.size)) return false;
        if (!is_calm(piece.counts) || !is_calm(piece.weights)) return false;
        copy(piece.counts, &piece.numbers);
        copy(piece.weights, &piece.loads);
        if (print_of(piece.numbers.data(), piece) != piece.print || !bones_fit(piece)) return false;
        piece.stage.held[0] = {piece.counts.at, &piece.numbers};
        piece.stage.held[1] = {piece.weights.at, &piece.loads};
        for (u32 k = 0; k < SKIN_MOVES; ++k) piece.stage.held[2 + k] = {piece.moving_at[k], k < piece.moves ? &piece.moving[k] : nullptr};
        return true;
    }

    typename std::map<u64, Piece *>::iterator first(u64 at) {
        auto k = pieces.upper_bound(at);
        if (k != pieces.begin() && std::prev(k)->second->end() > at) --k;
        return k;
    }

    typename std::map<u64, Piece *>::iterator drop(typename std::map<u64, Piece *>::iterator k) {
        if (k->second->called) k->second->dropped = true;
        else spare.push_back(k->second);
        return pieces.erase(k);
    }

    void call(Piece *piece) {
        piece->waits = false;
        piece->called = true;
        called.push_back(piece);
    }

    void call_all(u64 frame) {
        ++together;
        for (auto &[at, piece] : pieces)
            if (piece->waits && piece->frame == frame) ++made_together, call(piece);
    }

    bool add(const Stage &stage, const u32 *groups, const SkinShader &skin, const LateRange *ranges) {
        LateRange out = ranges[skin.out], counts = ranges[skin.counts], positions = ranges[skin.positions], weights = ranges[skin.weights];
        const u8 *latest[SKIN_MOVES];
        bool readable = true;
        for (u32 k = 0; k < skin.moves; ++k) {
            const LateRange &range = ranges[skin.moving[k]];
            latest[k] = (const u8 *)guest_latest(range.at, range.size);
            readable = readable && latest[k];
        }
        ++seen;
        if (spare.empty()) spare.push_back(new Piece());
        Piece *piece = spare.back();
        spare.pop_back();
        piece->out = out;
        piece->key = positions.at * 0x9E3779B97F4A7C15ull ^ copies[positions.at]++;
        piece->frame = now;
        auto last = drawn.try_emplace(piece->key, now).first;
        piece->waits = last->second + KEEP < now && readable && is_calm(counts) && is_calm(positions) && is_calm(weights);
        pieces[out.at] = piece;
        low = low < out.at ? low : out.at;
        high = high > piece->end() ? high : piece->end();
        if (!piece->waits) return false;
        ++left;
        piece->stage = stage;
        memcpy(piece->groups, groups, sizeof piece->groups);
        piece->counts = counts;
        piece->positions = positions;
        piece->weights = weights;
        piece->tables = skin.tables;
        piece->moves = skin.moves;
        for (u32 k = 0; k < skin.moves; ++k) {
            piece->moving[k].assign(latest[k], latest[k] + ranges[skin.moving[k]].size);
            piece->moving_at[k] = ranges[skin.moving[k]].at;
        }
        piece->print = print_of((const void *)counts.at, *piece);
        return true;
    }

public:
    u64 seen = 0, left = 0, made_alone = 0, made_together = 0, made_before = 0, together = 0, thrown = 0;

    bool put_off(const Stage &stage, const u32 *groups) {
        static const bool on = option(SET_LATE_SKINNING);
        const SkinShader *skin = on && groups ? gpu_shader_skin(stage.shader->info.pgm_hash) : nullptr;
        if (!skin) return false;
        LateRange ranges[MOST_BUFFERS];
        u32 count = 0;
        for (size_t k = 0; k < stage.shader->buffers.size(); ++k) {
            if (stage.shader->buffers[k].type != GCN_BUFFER_GUEST) continue;
            u32 words[4];
            gcn_buffer_desc about;
            if (count == MOST_BUFFERS || !gcn_shader_fetch_buffer_sharp(stage.shader->shader, (u32)k, stage.flat.data(), stage.code, words)) return false;
            gcn_decode_buffer(words, &about);
            if (about.size_bytes < 8 || !guest_present(about.base_address, about.size_bytes)) return false;
            ranges[count++] = {about.base_address, about.size_bytes};
        }
        return count == skin->out + 1 && add(stage, groups, *skin, ranges);
    }

    void read(u64 at, u64 size) {
        if (!size || at >= high || at + size <= low) return;
        for (auto k = first(at); k != pieces.end() && k->first < at + size; ++k) {
            Piece *piece = k->second;
            drawn[piece->key] = now;
            if (!piece->waits) continue;
            if (alone == ALONE) call_all(piece->frame);
            else ++alone, ++made_alone, call(piece);
        }
    }

    void wrote(u64 at, u64 size, bool whole) {
        if (!size || at >= high || at + size <= low) return;
        for (auto k = first(at); k != pieces.end() && k->first < at + size;) {
            Piece *piece = k->second;
            bool covered = whole && at <= piece->out.at && at + size >= piece->end();
            if (piece->waits && !covered) ++made_before, call(piece);
            k = drop(k);
        }
    }

    void uses(const Stage &stage, bool whole) {
        if (!stage.shader || !high) return;
        for (bool writes : {false, true})
            for (size_t k = 0; k < stage.shader->buffers.size(); ++k) {
                const gcn_buffer_binding &binding = stage.shader->buffers[k];
                u32 words[4];
                gcn_buffer_desc about;
                if (binding.type != GCN_BUFFER_GUEST || !(writes ? binding.is_written : binding.is_read || !binding.is_written)) continue;
                if (!gcn_shader_fetch_buffer_sharp(stage.shader->shader, (u32)k, stage.flat.data(), stage.code, words)) continue;
                gcn_decode_buffer(words, &about);
                if (writes) wrote(about.base_address, about.size_bytes, whole);
                else read(about.base_address, about.size_bytes);
            }
    }

    bool wanted(void) const { return !called.empty(); }

    template <typename Send>
    void launch(Send send) {
        std::vector<Piece *> list;
        list.swap(called);
        for (Piece *piece : list) {
            if (hold(*piece)) send(piece->stage, piece->groups);
            else ++thrown;
            piece->called = false;
            if (piece->dropped) spare.push_back(piece);
            piece->dropped = false;
        }
    }

    void print(void) const {
        if (seen) say("late skinning: %llu of %llu pieces left for later, %llu made one by one, %llu more in %llu goes at once, %llu before a write over them, %llu thrown away", left, seen, made_alone, made_together, together, made_before, thrown);
    }

    void frame(u64 number) {
        now = number;
        alone = 0;
        copies.clear();
        if (drawn.size() > MANY) drawn.clear();
        low = ~0ull, high = 0;
        for (auto k = pieces.begin(); k != pieces.end();) {
            Piece *piece = k->second;
            if (piece->frame + LIFE < now) {
                k = drop(k);
                continue;
            }
            low = low < piece->out.at ? low : piece->out.at;
            high = high > piece->end() ? high : piece->end();
            ++k;
        }
    }
};
