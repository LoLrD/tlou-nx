#include "stream.h"

#include <algorithm>
#include <stdlib.h>

extern "C" _Noreturn void stop(const char *format, ...);

namespace {

constexpr u64 ROOM = 4 << 20, BATCH = 64 << 10, PART = 64 << 10, LINE = 64, AHEAD = 512, NEAR = 256;

alignas(64) u64 written;
alignas(64) u64 done;
alignas(64) u32 bell;

struct alignas(64) {
    u8 *ring;
    void (*after)(DkCmdBuf commands, u32 number);
    bool threaded;
} fixed;

struct alignas(64) {
    u64 reserved, announced, finished, waits, wakes, behind;
} writer;

struct alignas(64) {
    DkCmdBuf target;
    u32 asleep;
} recorder;

template <bool STEPS>
void run(Record *record) {
    record->run(record + 1, recorder.target);
    if (STEPS && record->call) fixed.after(recorder.target, record->call);
}

template <bool STEPS>
void worker(void *unused) {
    u64 at = 0;
    for (;;) {
        u64 last = __atomic_load_n(&written, __ATOMIC_ACQUIRE), end = std::min(last, at + PART);
        if (at == last) {
            u32 seen = __atomic_load_n(&bell, __ATOMIC_SEQ_CST);
            __atomic_store_n(&recorder.asleep, 1, __ATOMIC_SEQ_CST);
            if (__atomic_load_n(&written, __ATOMIC_SEQ_CST) == at) host_wait(&bell, seen, HOST_FOREVER);
            __atomic_store_n(&recorder.asleep, 0, __ATOMIC_SEQ_CST);
            continue;
        }
        for (u64 asked = at; at < end;) {
            for (u64 most = std::min(end, at + NEAR); asked < most; asked += LINE) __builtin_prefetch(fixed.ring + asked % ROOM);
            Record *record = (Record *)(fixed.ring + at % ROOM);
            u32 size = record->size;
            if (record->run) run<STEPS>(record);
            at += size;
        }
        __atomic_store_n(&done, at, __ATOMIC_RELEASE);
    }
}

void wait_room(u64 end) {
    if (end - writer.finished <= ROOM) return;
    while (end - (writer.finished = __atomic_load_n(&done, __ATOMIC_ACQUIRE)) > ROOM) {
        ++writer.waits;
        stream_flush();
        host_sleep(20000);
    }
}

void lines_take(u64 from, u32 size) {
    for (u64 at = (from + LINE - 1) & ~(LINE - 1); at < from + size; at += LINE) __builtin_prefetch(fixed.ring + at % ROOM, 1);
}

}

void stream_target(DkCmdBuf commands) { recorder.target = commands; }
StreamCounts stream_counts(void) { return {writer.reserved, writer.waits, writer.wakes, writer.behind}; }

void *stream_room(u32 size) {
    if (!fixed.threaded) {
        writer.reserved = 0;
        Record *record = (Record *)fixed.ring;
        record->size = size;
        return record;
    }
    u64 left = ROOM - writer.reserved % ROOM;
    if (left < size) {
        wait_room(writer.reserved + left);
        *(Record *)(fixed.ring + writer.reserved % ROOM) = {nullptr, (u32)left, 0};
        writer.reserved += left;
    }
    wait_room(writer.reserved + size);
    lines_take(writer.reserved + AHEAD, size);
    Record *record = (Record *)(fixed.ring + writer.reserved % ROOM);
    record->size = size;
    writer.reserved += size;
    return record;
}

void stream_publish(void) {
    if (!fixed.threaded) return fixed.after ? run<true>((Record *)fixed.ring) : run<false>((Record *)fixed.ring);
    if (writer.reserved - writer.announced >= BATCH) stream_flush();
}

void stream_flush(void) {
    if (!fixed.threaded || writer.announced == writer.reserved) return;
    writer.announced = writer.reserved;
    writer.behind = std::max(writer.behind, writer.reserved - __atomic_load_n(&done, __ATOMIC_RELAXED));
    __atomic_store_n(&written, writer.reserved, __ATOMIC_SEQ_CST);
    if (!__atomic_load_n(&recorder.asleep, __ATOMIC_SEQ_CST)) return;
    ++writer.wakes;
    __atomic_add_fetch(&bell, 1, __ATOMIC_SEQ_CST);
    host_wake(&bell, false);
}

void stream_start(bool second_thread, void (*after_call)(DkCmdBuf commands, u32 number)) {
    fixed.ring = (u8 *)aligned_alloc(64, ROOM);
    fixed.threaded = second_thread;
    fixed.after = after_call;
    if (fixed.threaded && !host_thread_start(fixed.after ? worker<true> : worker<false>, NULL, 256 << 10, "gpu recorder", HOST_PRIORITY_GPU, HOST_ANY_CORE)) stop("cannot start the GPU recorder");
}
