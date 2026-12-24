#include "stream.h"

#include <stdlib.h>

extern "C" _Noreturn void stop(const char *format, ...);

namespace {

constexpr u64 ROOM = 4 << 20, BATCH = 16 << 10;

alignas(64) u64 written;
alignas(64) u64 done;
alignas(64) u32 bell;
u32 asleep;
u64 reserved, announced, waits;
u8 *ring;
bool threaded;
DkCmdBuf target;
void (*after)(DkCmdBuf commands, u32 number);

template <bool STEPS>
void run(Record *record) {
    record->run(record + 1, target);
    if (STEPS && record->call) after(target, record->call);
}

template <bool STEPS>
void worker(void *unused) {
    u64 at = 0;
    for (;;) {
        u64 end = __atomic_load_n(&written, __ATOMIC_ACQUIRE);
        if (at == end) {
            u32 seen = __atomic_load_n(&bell, __ATOMIC_SEQ_CST);
            __atomic_store_n(&asleep, 1, __ATOMIC_SEQ_CST);
            if (__atomic_load_n(&written, __ATOMIC_SEQ_CST) == at) host_wait(&bell, seen, HOST_FOREVER);
            __atomic_store_n(&asleep, 0, __ATOMIC_SEQ_CST);
            continue;
        }
        while (at != end) {
            Record *record = (Record *)(ring + at % ROOM);
            u32 size = record->size;
            if (record->run) run<STEPS>(record);
            at += size;
            __atomic_store_n(&done, at, __ATOMIC_RELEASE);
        }
    }
}

void wait_room(u64 end) {
    while (end - __atomic_load_n(&done, __ATOMIC_ACQUIRE) > ROOM) {
        ++waits;
        stream_flush();
        host_sleep(20000);
    }
}

}

void stream_target(DkCmdBuf commands) { target = commands; }
u64 stream_waits(void) { return waits; }

void *stream_room(u32 size) {
    if (!threaded) {
        reserved = 0;
        Record *record = (Record *)ring;
        record->size = size;
        return record;
    }
    u64 left = ROOM - reserved % ROOM;
    if (left < size) {
        wait_room(reserved + left);
        *(Record *)(ring + reserved % ROOM) = {nullptr, (u32)left, 0};
        reserved += left;
    }
    wait_room(reserved + size);
    Record *record = (Record *)(ring + reserved % ROOM);
    record->size = size;
    reserved += size;
    return record;
}

void stream_publish(void) {
    if (!threaded) return after ? run<true>((Record *)ring) : run<false>((Record *)ring);
    if (reserved - announced >= BATCH) stream_flush();
}

void stream_flush(void) {
    if (!threaded || announced == reserved) return;
    announced = reserved;
    __atomic_store_n(&written, reserved, __ATOMIC_SEQ_CST);
    if (!__atomic_load_n(&asleep, __ATOMIC_SEQ_CST)) return;
    __atomic_add_fetch(&bell, 1, __ATOMIC_SEQ_CST);
    host_wake(&bell, false);
}

void stream_start(bool second_thread, void (*after_call)(DkCmdBuf commands, u32 number)) {
    ring = (u8 *)aligned_alloc(64, ROOM);
    threaded = second_thread;
    after = after_call;
    if (threaded && !host_thread_start(after ? worker<true> : worker<false>, NULL, 256 << 10, "gpu recorder", HOST_PRIORITY_GPU, HOST_ANY_CORE)) stop("cannot start the GPU recorder");
}
