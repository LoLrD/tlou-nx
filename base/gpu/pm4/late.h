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
    static constexpr u32 ALONE = 8, ALONE_SOONER = 64, MOST_BUFFERS = 10, MOST_BONES = 32, BONE_SIZE = 48, BONE_SHIFT = 22, MANY = 65536, SHELVES = 40;
    static constexpr u32 PAGE = 12, PAGES = 1 << 14, HITS = 256, FEW_PAGES = 16;
    static constexpr u64 KEEP = 60, KEEP_SOONER = 4, KEEP_CLOTH = 4, LIFE = 1, REST = 4;

    struct Piece {
        Stage stage;
        u32 groups[4];
        LateRange counts, positions, weights, out;
        std::vector<u8> moving[SKIN_MOVES];
        u64 key, frame, print, moving_at[SKIN_MOVES], moving_size[SKIN_MOVES], *drawn;
        u32 tables, moves, shelf;
        bool waits, called, dropped, placed;

        u64 end(void) const { return out.at + out.size; }
    };

    struct Copies {
        u64 frame;
        u32 count;
    };

    struct Cloth {
        Stage stage;
        u32 groups[4];
        LateRange out;
        u64 key, frame, phase;
        bool waits;

        bool meets(u64 at, u64 size) const { return at < out.at + out.size && at + size > out.at; }
    };

    using Pieces = std::map<u64, Piece *>;
    Pieces pieces;
    std::vector<typename Pieces::node_type> nodes;
    std::vector<Piece *> spare[SHELVES], called;
    std::vector<Cloth *> cloths, spare_cloths, called_cloths;
    std::unordered_map<u64, u64> worn;
    std::vector<LateRange> writing;
    std::unordered_map<u64, u64> drawn;
    std::unordered_map<u64, Copies> copies;
    std::vector<u16> pages = std::vector<u16>(PAGES);
    std::vector<u8> numbers, loads;
    Piece *hits[HITS] = {};
    u64 low = ~0ull, high = 0, cloth_low = ~0ull, cloth_high = 0;
    u32 alone = 0, made = 0;

    static u64 ends(const void *bytes, u64 size) {
        u64 first, last;
        memcpy(&first, bytes, 8);
        memcpy(&last, (const u8 *)bytes + size - 8, 8);
        return first * 0x9E3779B97F4A7C15ull ^ last;
    }

    static u64 print_of(const void *numbers, const Piece &piece) { return ends(numbers, piece.counts.size) * 31 ^ ends((const void *)piece.positions.at, piece.positions.size); }

    static void copy(const LateRange &range, std::vector<u8> *out) { out->assign((const u8 *)range.at, (const u8 *)range.at + range.size); }

    void shelve(Piece *piece) { spare[piece->shelf].push_back(piece); }

    Piece *take(u64 size) {
        u32 shelf = size ? 64 - (u32)__builtin_clzll(size) : 0;
        if (spare[shelf].empty()) {
            Piece *piece = new Piece();
            piece->shelf = shelf;
            ++made;
            return piece;
        }
        Piece *piece = spare[shelf].back();
        spare[shelf].pop_back();
        return piece;
    }

    static bool is_calm(const LateRange &range) { return guest_latest(range.at, range.size) == (const void *)range.at; }

    bool bones_fit(const Piece &piece) const {
        const u32 *counted = (const u32 *)numbers.data(), *weighed = (const u32 *)loads.data();
        u64 bones = ~0ull;
        for (u32 k = 0; k < piece.tables; ++k) bones = bones < piece.moving_size[k] / BONE_SIZE ? bones : piece.moving_size[k] / BONE_SIZE;
        for (u64 k = 0; k < numbers.size() / 8; ++k) {
            u32 count = counted[2 * k], from = counted[2 * k + 1];
            if (count > MOST_BONES || from + 4ull * count > loads.size()) return false;
            for (u32 n = 0; n < count; ++n)
                if (weighed[from / 4 + n] >> BONE_SHIFT >= bones) return false;
        }
        return true;
    }

    bool hold(Piece &piece) {
        for (const LateRange &range : {piece.counts, piece.positions, piece.weights, piece.out})
            if (!guest_present(range.at, range.size)) return false;
        if (!is_calm(piece.counts) || !is_calm(piece.weights)) return false;
        copy(piece.counts, &numbers);
        copy(piece.weights, &loads);
        if (print_of(numbers.data(), piece) != piece.print || !bones_fit(piece)) return false;
        piece.stage.held[0] = {piece.counts.at, &numbers};
        piece.stage.held[1] = {piece.weights.at, &loads};
        for (u32 k = 0; k < SKIN_MOVES; ++k) piece.stage.held[2 + k] = {piece.moving_at[k], k < piece.moves && !piece.moving[k].empty() ? &piece.moving[k] : nullptr};
        return true;
    }

    void place(const Piece &piece, u16 more) {
        for (u64 page = piece.out.at >> PAGE; page <= (piece.end() - 1) >> PAGE; ++page) pages[page % PAGES] += more;
    }

    bool is_near(u64 at, u64 size) const {
        if (at >= high || at + size <= low) return false;
        u64 from = at >> PAGE, to = (at + size - 1) >> PAGE;
        bool near = to - from >= FEW_PAGES;
        for (u64 page = from; page <= to && !near; ++page) near = pages[page % PAGES];
        return near;
    }

    typename Pieces::iterator first(u64 at) {
        auto k = pieces.upper_bound(at);
        if (k != pieces.begin() && std::prev(k)->second->end() > at) --k;
        return k;
    }

    typename Pieces::iterator drop(typename Pieces::iterator k) {
        Piece *piece = k->second;
        place(*piece, (u16)-1);
        piece->placed = false;
        if (piece->called) piece->dropped = true;
        else shelve(piece);
        auto next = std::next(k);
        nodes.push_back(pieces.extract(k));
        return next;
    }

    void put(Piece *piece) {
        if (auto old = pieces.find(piece->out.at); old != pieces.end()) drop(old);
        if (nodes.empty()) {
            pieces.emplace(piece->out.at, piece);
        } else {
            nodes.back().key() = piece->out.at;
            nodes.back().mapped() = piece;
            pieces.insert(std::move(nodes.back()));
            nodes.pop_back();
        }
        place(*piece, 1);
        piece->placed = true;
    }

    static bool sooner(void) {
        static const bool on = option(SET_LATE_SOONER);
        return on;
    }

    void seen_drawn(Piece *piece) {
        *piece->drawn = gpu_frame;
        if (!piece->waits) return;
        if (piece->frame < gpu_frame) return void(++closed);
        if (alone == (sooner() ? ALONE_SOONER : ALONE)) call_all(piece->frame);
        else if (sooner()) ++alone, call_body(*piece);
        else ++alone, ++made_alone, call(piece);
    }

    bool is_made(const LateRange &range) const {
        return range.at < cloth_high && range.at + range.size > cloth_low && first_of(range);
    }

    const Cloth *first_of(const LateRange &out) const {
        for (const Cloth *cloth : cloths)
            if (cloth->frame == gpu_frame && cloth->meets(out.at, out.size)) return cloth;
        return nullptr;
    }

    void wear(u64 at, u64 size) {
        if (at >= cloth_high || at + size <= cloth_low) return;
        for (Cloth *cloth : cloths) {
            if (!cloth->meets(at, size)) continue;
            worn[cloth->key] = gpu_frame;
            if (!cloth->waits || cloth->frame < gpu_frame) continue;
            cloth->waits = false;
            ++cloth_worn;
            called_cloths.push_back(cloth);
        }
    }

    void call(Piece *piece) {
        for (u32 k = 0; k < piece->moves; ++k)
            if (piece->moving[k].empty()) wear(piece->moving_at[k], piece->moving_size[k]);
        piece->waits = false;
        piece->called = true;
        called.push_back(piece);
    }

    void call_body(const Piece &body) {
        for (auto &[at, piece] : pieces)
            if (piece->waits && piece->frame == body.frame && piece->moving_at[0] == body.moving_at[0]) ++made_alone, call(piece);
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
        u64 moving = 0;
        for (u32 k = 0; k < skin.moves; ++k) {
            const LateRange &range = ranges[skin.moving[k]];
            latest[k] = (const u8 *)guest_latest(range.at, range.size);
            if (is_made(range)) latest[k] = nullptr;
            else readable = readable && latest[k], moving += range.size;
        }
        ++seen;
        Copies &copy = copies[positions.at];
        if (copy.frame != gpu_frame) copy = {gpu_frame, 0};
        u64 key = positions.at * 0x9E3779B97F4A7C15ull ^ copy.count++, *last = &drawn.try_emplace(key, gpu_frame).first->second;
        bool waits = *last + (sooner() ? KEEP_SOONER : KEEP) < gpu_frame && readable && is_calm(counts) && is_calm(positions) && is_calm(weights);
        Piece *piece = take(waits ? moving : 0);
        piece->out = out;
        piece->key = key;
        piece->frame = gpu_frame;
        piece->drawn = last;
        piece->waits = waits;
        put(piece);
        low = low < out.at ? low : out.at;
        high = high > piece->end() ? high : piece->end();
        for (u32 k = 0; k < skin.moves && !waits; ++k) wear(ranges[skin.moving[k]].at, ranges[skin.moving[k]].size);
        if (!waits) return false;
        ++left;
        piece->stage = stage;
        memcpy(piece->groups, groups, sizeof piece->groups);
        piece->counts = counts;
        piece->positions = positions;
        piece->weights = weights;
        piece->tables = skin.tables;
        piece->moves = skin.moves;
        for (u32 k = 0; k < skin.moves; ++k) {
            const LateRange &range = ranges[skin.moving[k]];
            piece->moving[k].clear();
            if (latest[k]) piece->moving[k].assign(latest[k], latest[k] + range.size);
            piece->moving_at[k] = range.at;
            piece->moving_size[k] = range.size;
        }
        piece->print = print_of((const void *)counts.at, *piece);
        return true;
    }

    bool put_off_cloth(const Stage &stage, const u32 *groups, const ClothShader &shader) {
        LateRange out, state;
        if (!range_of(stage, shader.out, &out) || !range_of(stage, shader.state, &state)) return false;
        if (spare_cloths.empty()) spare_cloths.push_back(new Cloth());
        Cloth *cloth = spare_cloths.back();
        spare_cloths.pop_back();
        cloth->out = out;
        cloth->key = state.at;
        cloth->frame = gpu_frame;
        const Cloth *first = first_of(out);
        bool idle = worn.try_emplace(state.at, gpu_frame).first->second + KEEP_CLOTH < gpu_frame;
        cloth->phase = first ? first->phase : state.at >> 8;
        cloth->waits = first ? first->waits : idle && (gpu_frame + cloth->phase) % REST;
        cloth_kept += idle && !cloth->waits;
        cloths.push_back(cloth);
        cloth_low = cloth_low < out.at ? cloth_low : out.at;
        cloth_high = cloth_high > out.at + out.size ? cloth_high : out.at + out.size;
        ++cloth_seen;
        if (!cloth->waits) return false;
        cloth->stage = stage;
        memcpy(cloth->groups, groups, sizeof cloth->groups);
        return true;
    }

    static bool range_of(const Stage &stage, u32 number, LateRange *range) {
        u32 words[4];
        gcn_buffer_desc about;
        if (number >= stage.shader->buffers.size() || !gcn_shader_fetch_buffer_sharp(stage.shader->shader, number, stage.flat.data(), stage.code, words)) return false;
        gcn_decode_buffer(words, &about);
        *range = {about.base_address, about.size_bytes};
        return about.size_bytes && guest_present(about.base_address, about.size_bytes);
    }

public:
    u64 cloth_seen = 0, cloth_worn = 0, cloth_kept = 0, cloth_rested = 0;
    u64 seen = 0, left = 0, made_alone = 0, made_together = 0, made_before = 0, together = 0, thrown = 0, closed = 0, cut = 0;

    bool put_off(const Stage &stage, const u32 *groups) {
        static const bool on = option(SET_LATE_SKINNING);
        static const bool cloth_on = option(SET_LATE_CLOTH);
        const SkinShader *skin = on && groups ? gpu_shader_skin(stage.shader->info.pgm_hash) : nullptr;
        const ClothShader *cloth = on && cloth_on && groups && !skin ? gpu_shader_cloth(stage.shader->info.pgm_hash) : nullptr;
        if (cloth) return put_off_cloth(stage, groups, *cloth);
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

    void read(u64 at, u64 size, bool wears = true) {
        if (wears) wear(at, size);
        if (!size || at >= high || at + size <= low) return;
        Piece *&hit = hits[(at >> PAGE) % HITS];
        if (hit && hit->placed && at >= hit->out.at && at + size <= hit->end()) return seen_drawn(hit);
        if (!is_near(at, size)) return;
        for (auto k = first(at); k != pieces.end() && k->first < at + size; ++k) seen_drawn(hit = k->second);
    }

    void wrote(u64 at, u64 size, bool whole) {
        if (!size || !is_near(at, size)) return;
        for (auto k = first(at); k != pieces.end() && k->first < at + size;) {
            Piece *piece = k->second;
            bool covered = whole && at <= piece->out.at && at + size >= piece->end();
            if (piece->waits && !covered && piece->frame >= gpu_frame) ++made_before, call(piece);
            k = drop(k);
        }
    }

    void uses(const Stage &stage, bool whole) {
        if (!stage.shader || !(high || cloth_high)) return;
        bool skin = gpu_shader_skin(stage.shader->info.pgm_hash), cloth = gpu_shader_cloth(stage.shader->info.pgm_hash);
        writing.clear();
        for (size_t k = 0; k < stage.shader->buffers.size(); ++k) {
            const gcn_buffer_binding &binding = stage.shader->buffers[k];
            u32 words[4];
            gcn_buffer_desc about;
            if (binding.type != GCN_BUFFER_GUEST || !gcn_shader_fetch_buffer_sharp(stage.shader->shader, (u32)k, stage.flat.data(), stage.code, words)) continue;
            gcn_decode_buffer(words, &about);
            if (binding.is_written) writing.push_back({about.base_address, about.size_bytes});
            if (skin && is_made({about.base_address, about.size_bytes})) continue;
            if (binding.is_read || !binding.is_written) read(about.base_address, about.size_bytes, !cloth);
        }
        for (const LateRange &range : writing) wrote(range.at, range.size, whole);
    }

    bool wanted(void) const { return !called.empty() || !called_cloths.empty(); }

    template <typename Send>
    void launch(Send send) {
        std::vector<Cloth *> first;
        first.swap(called_cloths);
        for (Cloth *cloth : first) send(cloth->stage, cloth->groups);
        std::vector<Piece *> list;
        list.swap(called);
        for (Piece *piece : list) {
            if (hold(*piece)) send(piece->stage, piece->groups);
            else ++thrown;
            piece->called = false;
            if (piece->dropped) shelve(piece);
            piece->dropped = false;
        }
    }

    u64 room(void) const {
        u64 bytes = numbers.capacity() + loads.capacity();
        auto count = [&](const Piece *piece) {
            for (const std::vector<u8> &moving : piece->moving) bytes += moving.capacity();
        };
        for (const std::vector<Piece *> &shelf : spare)
            for (const Piece *piece : shelf) count(piece);
        for (const auto &[at, piece] : pieces) count(piece);
        return bytes;
    }

    void print(void) const {
        if (cloth_seen) say("late cloth: %llu runs asked, %llu left out, %llu run just before a reader, %llu run to keep up", cloth_seen, cloth_rested, cloth_worn, cloth_kept);
        if (seen) say("late skinning: %llu of %llu pieces left for later, %llu made one by one, %llu more in %llu goes at once, %llu before a write over them, %llu thrown away, %llu asked after their frame, %llu passes cut; %llu KB kept in %u pieces", left, seen, made_alone, made_together, together, made_before, thrown, closed, cut, room() >> 10, made);
    }

    void frame(void) {
        alone = 0;
        if (copies.size() > MANY) copies.clear();
        cloth_low = ~0ull, cloth_high = 0;
        for (size_t k = 0; k < cloths.size();) {
            Cloth *cloth = cloths[k];
            if (cloth->frame + LIFE < gpu_frame) {
                cloth_rested += cloth->waits;
                spare_cloths.push_back(cloth);
                cloths.erase(cloths.begin() + (ptrdiff_t)k);
                continue;
            }
            cloth_low = cloth_low < cloth->out.at ? cloth_low : cloth->out.at;
            cloth_high = cloth_high > cloth->out.at + cloth->out.size ? cloth_high : cloth->out.at + cloth->out.size;
            ++k;
        }
        bool forgets = drawn.size() > MANY;
        if (forgets) drawn.clear();
        low = ~0ull, high = 0;
        for (auto k = pieces.begin(); k != pieces.end();) {
            Piece *piece = k->second;
            if (piece->frame + LIFE < gpu_frame) {
                k = drop(k);
                continue;
            }
            low = low < piece->out.at ? low : piece->out.at;
            high = high > piece->end() ? high : piece->end();
            if (forgets) piece->drawn = &drawn.try_emplace(piece->key, gpu_frame).first->second;
            ++k;
        }
    }
};
