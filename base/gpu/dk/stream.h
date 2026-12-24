#pragma once

#include <deko3d.h>

#include <new>
#include <type_traits>

#include "../pm4/numbers.h"

struct Record {
    void (*run)(void *data, DkCmdBuf commands);
    u32 size, pad;
};

void *stream_room(u32 size);
void stream_publish(void);
void stream_flush(void);
void stream_start(bool second_thread);
void stream_target(DkCmdBuf commands);
u64 stream_waits(void);

template <typename Work>
void put(Work work) {
    static_assert(std::is_trivially_copyable_v<Work> && alignof(Work) <= 16);
    Record *record = (Record *)stream_room(sizeof(Record) + ((sizeof(Work) + 15) & ~15ull));
    record->run = [](void *data, DkCmdBuf commands) { (*(Work *)data)(commands); };
    new (record + 1) Work(work);
    stream_publish();
}
