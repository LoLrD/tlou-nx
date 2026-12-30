#pragma once

#include <algorithm>
#include <deque>
#include <iterator>
#include <string.h>
#include <vector>

#include "host.h"
#include "numbers.h"

bool guest_present(u64 at, u64 size);

class Pending {
    static constexpr u32 PAGE = 16, PAGES = 1u << 20, PIECE = 14, SLOTS = 32, KEEP = 4096, SMALL = 256, LINE = 64, NAMES = 1024;

    struct Write {
        u64 at, end, batch;
        std::vector<u8> known, before;
        u64 next;
    };
    struct Span {
        u64 start, end;
    };

    std::deque<Write> writes;
    Write coming = {};
    std::vector<u32> pages = std::vector<u32>(PAGES);
    Span calm[SLOTS] = {};
    u64 mappings = 0, gone = 0, settled = 0, last[NAMES] = {};

    const Write *find(u64 at, u64 size, u64 done) {
        if (is_calm(at, size)) return nullptr;
        settle(done);
        u64 end = at + size, low = at >> PIECE << PIECE, high = low + (1ull << PIECE);
        if (is_near(at, size, done))
            for (auto write = writes.rbegin(); write != writes.rend() && write->batch > done; ++write) {
                if (at < write->end && end > write->at) return &*write;
                if (write->end <= at) low = std::max(low, write->end);
                else high = std::min(high, write->at);
            }
        if (end <= high) calm[(at >> PIECE) % SLOTS] = {low, high};
        return nullptr;
    }

    bool is_newest(u64 at, u64 end) const {
        return std::none_of(std::next(writes.begin(), (long)settled + 1), writes.end(), [=](const Write &write) { return at < write.end && end > write.at; });
    }

    void follow(u64 at, u64 end) {
        u64 &before = last[(at >> 4 ^ at >> 14) % NAMES], number = gone + writes.size();
        if (before > gone)
            if (Write &write = writes[before - gone - 1]; write.at == at && write.end == end) write.next = number + 1;
        before = number + 1;
    }

    void remember(Write &write) {
        u64 began = host_now();
        write.before.assign((const u8 *)write.at, (const u8 *)write.end);
        follow(write.at, write.end);
        spent += host_now() - began;
    }

    void restore(const Write &write) {
        for (u64 at = write.at, end; at < write.end; at = end) {
            end = std::min(write.end, (at | (LINE - 1)) + 1);
            const u8 *before = write.before.data() + (at - write.at), *known = write.known.data() + (at - write.at);
            if (memcmp((const void *)at, before, end - at) || !memcmp(before, known, end - at) || !is_newest(at, end)) continue;
            memcpy((void *)at, known, end - at);
            ++undone;
        }
    }

    void settle(const Write &write) {
        if (write.known.empty() || write.end - write.at > SMALL || !guest_present(write.at, write.end - write.at)) return;
        u64 began = host_now();
        if (!write.before.empty()) restore(write);
        if (write.next) writes[write.next - gone - 1].before.assign((const u8 *)write.at, (const u8 *)write.end);
        spent += host_now() - began;
    }

    void settle(u64 done) {
        for (; settled < writes.size() && writes[settled].batch <= done; ++settled) settle(writes[settled]);
    }

public:
    u64 undone = 0, spent = 0;

    void mapped(u64 version) {
        if (version == mappings) return;
        std::fill(std::begin(calm), std::end(calm), Span{});
        mappings = version;
    }

    bool is_calm(u64 at, u64 size) const {
        const Span &span = calm[(at >> PIECE) % SLOTS];
        return at >= span.start && at < span.end && size <= span.end - at;
    }

    bool is_near(u64 at, u64 size, u64 done) const {
        for (u64 page = at >> PAGE; page <= (at + size - 1) >> PAGE; ++page)
            if (pages[page % PAGES] > done) return true;
        return false;
    }

    void write(u64 at, u64 size, u64 batch) {
        for (u64 page = at >> PAGE; page <= (at + size - 1) >> PAGE; ++page) pages[page % PAGES] = (u32)batch;
        for (Span &span : calm)
            if (at < span.end && at + size > span.start) span = {};
        bool expected = coming.at == at && coming.end == at + size;
        Write made = {at, at + size, batch, expected ? std::move(coming.known) : std::vector<u8>(), {}, 0};
        if (!made.known.empty() && size <= SMALL) remember(made);
        writes.push_back(std::move(made));
        coming = {};
    }

    void finished(u64 done) {
        settle(done);
        for (; settled; writes.pop_front(), ++gone) --settled;
    }

    u64 batch(u64 at, u64 size, u64 done) {
        const Write *write = find(at, size, done);
        return write ? write->batch : 0;
    }

    const void *latest(u64 at, u64 size, u64 done) {
        const Write *write = find(at, size, done);
        if (!write) return (const void *)at;
        return !write->known.empty() && at >= write->at && at + size <= write->end ? write->known.data() + (at - write->at) : nullptr;
    }

    void copying(u64 to, u64 from, u64 size, u64 done) {
        const u8 *data = size <= KEEP ? (const u8 *)latest(from, size, done) : nullptr;
        if (data) coming = {to, to + size, 0, std::vector<u8>(data, data + size), {}, 0};
    }
};
