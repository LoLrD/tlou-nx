#pragma once

#include <vector>

#include "numbers.h"

struct Marks {
    u32 sampled, stored, drawn;
};

enum class Use { Sample, Store, Draw };

class Hazards {
    static constexpr u32 PAGE = 16, PAGES = 1u << 20, MOST = 96;

    struct Range {
        u64 start, end;
    };

    std::vector<Range> writes, unfetched, fresh_writes, fresh_reads;
    std::vector<u32 *> fresh_marks;
    std::vector<u32> reads = std::vector<u32>(PAGES);
    u32 epoch = 1;
    bool needed = false, reads_all = false, writes_all = false, fresh_all = false, fresh_all_written = false, unfetched_all = false;

    static bool meets(const std::vector<Range> &ranges, u64 start, u64 end) {
        for (const Range &range : ranges)
            if (start < range.end && end > range.start) return true;
        return false;
    }

    bool written(u64 start, u64 end) const { return writes_all || meets(writes, start, end); }

    bool read(u64 start, u64 end) const {
        if (reads_all) return true;
        for (u64 page = start >> PAGE; page <= (end - 1) >> PAGE; ++page)
            if (reads[page % PAGES] == epoch) return true;
        return false;
    }

public:
    u64 asked = 0, placed = 0;

    void range(u64 at, u64 size, bool write) {
        if (!size) return;
        needed = needed || written(at, at + size) || (write && read(at, at + size));
        (write ? fresh_writes : fresh_reads).push_back({at, at + size});
    }

    void arguments(u64 at, u64 size) {
        range(at, size, false);
        needed = needed || unfetched_all || meets(unfetched, at, at + size);
    }

    void everything(bool write) {
        needed = needed || write || writes_all || !writes.empty();
        fresh_all = true;
        fresh_all_written |= write;
    }

    void image(Marks &marks, Use use) {
        needed = needed || marks.stored == epoch || (use != Use::Draw && marks.drawn == epoch) || (use != Use::Sample && marks.sampled == epoch);
        fresh_marks.push_back(use == Use::Sample ? &marks.sampled : use == Use::Store ? &marks.stored : &marks.drawn);
    }

    void forget(void) {
        fresh_reads.clear();
        fresh_writes.clear();
        fresh_marks.clear();
        needed = fresh_all = fresh_all_written = false;
    }

    void passed(bool whole = true) {
        if (whole) unfetched.clear();
        else unfetched.insert(unfetched.end(), writes.begin(), writes.end());
        unfetched_all = !whole && (unfetched_all || writes_all);
        writes.clear();
        reads_all = writes_all = false;
        ++epoch;
        ++placed;
    }

    bool take(bool force, bool whole = true) {
        ++asked;
        bool now = force || needed || writes.size() > MOST;
        if (now) passed(whole);
        for (const Range &range : fresh_reads)
            for (u64 page = range.start >> PAGE; page <= (range.end - 1) >> PAGE; ++page) reads[page % PAGES] = epoch;
        writes.insert(writes.end(), fresh_writes.begin(), fresh_writes.end());
        for (u32 *mark : fresh_marks) *mark = epoch;
        reads_all |= fresh_all;
        writes_all |= fresh_all_written;
        forget();
        return now;
    }
};
