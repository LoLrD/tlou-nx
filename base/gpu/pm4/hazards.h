#pragma once

#include <vector>

#include "numbers.h"

struct Marks {
    u32 sampled, stored, drawn;
};

enum class Use { Sample, Store, Draw };

class Hazards {
    static constexpr u32 PAGE = 16, PAGES = 1u << 20, MOST = 96, READS_MOST = 4096, GAP = 16;

    struct Range {
        u64 start, end;
        u32 kin;
    };

    std::vector<Range> writes, unfetched, exact_reads, fresh_writes, fresh_reads;
    std::vector<u32 *> fresh_marks;
    std::vector<u32> reads = std::vector<u32>(PAGES);
    u32 epoch = 1;
    bool needed = false, reads_all = false, writes_all = false, fresh_all = false, fresh_all_written = false, unfetched_all = false;

    static bool meets(const std::vector<Range> &ranges, u64 start, u64 end, u32 kin = 0) {
        for (const Range &range : ranges)
            if (start < range.end && end > range.start && !(kin && range.kin == kin)) return true;
        return false;
    }

    bool written(u64 start, u64 end, u32 kin) const { return writes_all || meets(writes, start, end, kin); }

    bool read(u64 start, u64 end, u32 kin) const {
        if (reads_all) return true;
        for (u64 page = start >> PAGE; page <= (end - 1) >> PAGE; ++page)
            if (reads[page % PAGES] == epoch) return !exact || exact_reads.size() > READS_MOST || meets(exact_reads, start, end, kin);
        return false;
    }

    void write_add(const Range &range) {
        Range *last = exact && !writes.empty() ? &writes.back() : nullptr;
        if (last && last->kin == range.kin && range.start >= last->start && range.start <= last->end + GAP) last->end = last->end > range.end ? last->end : range.end;
        else writes.push_back(range);
    }

public:
    bool exact = true;
    u64 asked = 0, placed = 0;

    void range(u64 at, u64 size, bool write, u32 kin = 0) {
        if (!size) return;
        if (!exact) kin = 0;
        needed = needed || written(at, at + size, kin) || (write && read(at, at + size, kin));
        (write ? fresh_writes : fresh_reads).push_back({at, at + size, kin});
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
        exact_reads.clear();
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
        if (exact_reads.size() <= READS_MOST) exact_reads.insert(exact_reads.end(), fresh_reads.begin(), fresh_reads.end());
        for (const Range &range : fresh_writes) write_add(range);
        for (u32 *mark : fresh_marks) *mark = epoch;
        reads_all |= fresh_all;
        writes_all |= fresh_all_written;
        forget();
        return now;
    }
};
