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
    static constexpr u32 ALONE = 8, MOST_BONES = 32, MANY = 65536;
    static constexpr u64 KEEP = 60, LIFE = 1;

    struct Piece {
        Stage stage;
        u32 groups[4];
        LateRange counts, positions, weights, out;
        std::vector<u8> bones;
        u64 key, frame, print;
        bool waits, called, dropped;

        u64 end(void) const { return out.at + out.size; }
    };

    std::map<u64, Piece *> pieces;
    std::vector<Piece *> spare, called;
    std::unordered_map<u64, u64> drawn;
    std::unordered_map<u64, u32> copies;
    u64 now = 1, low = ~0ull, high = 0;
    u32 alone = 0;

    static u64 ends(const LateRange &range) {
        u64 first, last;
        memcpy(&first, (const void *)range.at, 8);
        memcpy(&last, (const void *)(range.at + range.size - 8), 8);
        return first * 0x9E3779B97F4A7C15ull ^ last;
    }

    static u64 print_of(const Piece &piece) { return ends(piece.counts) * 31 ^ ends(piece.positions); }

    static bool is_calm(const LateRange &range) { return guest_latest(range.at, range.size) == (const void *)range.at; }

    static bool is_whole(const Piece &piece) {
        for (const LateRange &range : {piece.counts, piece.positions, piece.weights, piece.out})
            if (!guest_present(range.at, range.size)) return false;
        if (!is_calm(piece.counts) || print_of(piece) != piece.print) return false;
        const u32 *counts = (const u32 *)piece.counts.at;
        for (u64 k = 0; k < piece.counts.size / 8; ++k)
            if (counts[2 * k] > MOST_BONES || counts[2 * k + 1] + 4ull * counts[2 * k] > piece.weights.size) return false;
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

    bool add(const Stage &stage, const u32 *groups, const SkinShader &skin, const LateRange *ranges, u32 count) {
        LateRange out = ranges[count - 1], counts = ranges[skin.counts], positions = ranges[skin.positions], bones = ranges[skin.bones];
        const u8 *latest = (const u8 *)guest_latest(bones.at, bones.size);
        ++seen;
        if (spare.empty()) spare.push_back(new Piece());
        Piece *piece = spare.back();
        spare.pop_back();
        piece->out = out;
        piece->key = positions.at * 0x9E3779B97F4A7C15ull ^ copies[positions.at]++;
        piece->frame = now;
        auto last = drawn.try_emplace(piece->key, now).first;
        piece->waits = last->second + KEEP < now && latest && is_calm(counts) && is_calm(positions);
        pieces[out.at] = piece;
        low = low < out.at ? low : out.at;
        high = high > piece->end() ? high : piece->end();
        if (!piece->waits) return false;
        ++left;
        piece->stage = stage;
        memcpy(piece->groups, groups, sizeof piece->groups);
        piece->counts = counts;
        piece->positions = positions;
        piece->weights = ranges[skin.weights];
        piece->bones.assign(latest, latest + bones.size);
        piece->stage.held_at = bones.at;
        piece->print = print_of(*piece);
        return true;
    }

public:
    u64 seen = 0, left = 0, made_alone = 0, made_together = 0, made_before = 0, together = 0, thrown = 0;

    bool put_off(const Stage &stage, const u32 *groups) {
        static const bool on = option(SET_LATE_SKINNING);
        const SkinShader *skin = on && groups ? gpu_shader_skin(stage.shader->info.pgm_hash) : nullptr;
        if (!skin) return false;
        LateRange ranges[8];
        u32 count = 0;
        for (size_t k = 0; k < stage.shader->buffers.size(); ++k) {
            if (stage.shader->buffers[k].type != GCN_BUFFER_GUEST) continue;
            u32 words[4];
            gcn_buffer_desc about;
            if (count == 8 || !gcn_shader_fetch_buffer_sharp(stage.shader->shader, (u32)k, stage.flat.data(), stage.code, words)) return false;
            gcn_decode_buffer(words, &about);
            if (about.size_bytes < 8 || !guest_present(about.base_address, about.size_bytes)) return false;
            ranges[count++] = {about.base_address, about.size_bytes};
        }
        return count == skin->bones + 2 && add(stage, groups, *skin, ranges, count);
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
            piece->stage.held = piece->bones.data();
            if (is_whole(*piece)) send(piece->stage, piece->groups);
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
