#pragma once

#include "render.h"

u64 batch_done(void);

class Farthest {
public:
    enum { KEPT = 8 };

private:
    enum { READ_BACK = 5 };
    struct One {
        u64 number, batch;
        u32 width, height;
    } ones[KEPT] = {};
    u64 made = 0;

public:
    static constexpr u64 LINE = FAR_COLUMNS * sizeof(float), PIECE = FAR_ROWS * LINE, ROOM = PIECE * KEPT;

    static u32 cells(u32 size) { return (size + FAR_CELL - 1) / FAR_CELL; }
    static bool fits(u32 width, u32 height) { return cells(width) <= FAR_COLUMNS && cells(height) <= FAR_ROWS; }

    u64 turn(void) const { return made % KEPT; }
    u64 place(void) const { return turn() * PIECE; }

    void add(u64 number, u64 batch, u32 width, u32 height) {
        ones[made % KEPT] = {number, batch, width, height};
        __atomic_store_n(&made, made + 1, __ATOMIC_RELEASE);
    }

    bool newest(const u8 *room, FarDepth *out) const {
        u64 end = __atomic_load_n(&made, __ATOMIC_ACQUIRE), done = batch_done();
        for (u64 k = end; k && end - k < READ_BACK; --k) {
            const One &one = ones[(k - 1) % KEPT];
            if (one.batch > done) continue;
            *out = {one.number, one.width, one.height, cells(one.width), cells(one.height), (const float *)(room + (k - 1) % KEPT * PIECE)};
            return true;
        }
        return false;
    }
};
