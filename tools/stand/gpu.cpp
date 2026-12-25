#include "stand.h"

#include <atomic>
#include <deque>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

u32 registers[8][0x2000];

namespace {

constexpr u32 ROOM = 2048, REPORT = 0x6C0, COUNTER = 2, SAMPLES_PASSED = 0x15, LAUNCH = 0x6C, DATA = 0x6D, SEND_JOB = 0xAD, COPY = 0xC0, MACROS = 0xE00;
constexpr u32 DRAW = 0xE06, DRAW_INDEXED = 0xE08;

Piece ring[ROOM];
std::atomic<u64> sent, done;
std::atomic<u32> stopped;
u32 mode, subchannel, method, left;
bool first;
std::vector<u32> macro;
u8 *inline_to;
u64 inline_left, draws, jobs, copies, words_run;

u64 now(void) {
    timespec time;
    clock_gettime(CLOCK_MONOTONIC, &time);
    return (u64)time.tv_sec * 1000000000 + (u64)time.tv_nsec;
}

u64 ticks(void) { return now() * 384 / 625; }

void rest(u64 ns) {
    timespec time = {(time_t)(ns / 1000000000), (long)(ns % 1000000000)};
    nanosleep(&time, nullptr);
}

void report(u64 at, u64 value, bool one) {
    u8 *to = cpu_of(at, one ? 4 : 16);
    if (!to) return trouble("address", "a mark goes to %#llx, which the GPU was never given", at);
    if (!one) ((u64 *)to)[1] = ticks();
    if (one) __atomic_store_n((u32 *)to, (u32)value, __ATOMIC_RELEASE);
    else __atomic_store_n((u64 *)to, value, __ATOMIC_RELEASE);
}

void copy_run(void) {
    u64 from = address_of(TO_COPY, 0x100), to = address_of(TO_COPY, 0x102), size = registers[TO_COPY][0x106];
    u8 *source = cpu_of(from, size), *target = cpu_of(to, size);
    ++copies;
    if (!source || !target) return trouble("address", "a copy of %llu bytes from %#llx (%s) to %#llx (%s) leaves its memory", size, from, place_name(from), to, place_name(to));
    memcpy(target, source, size);
}

void inline_begin(void) {
    inline_left = registers[subchannel][0x60];
    u64 at = address_of(subchannel, 0x62);
    inline_to = cpu_of(at, inline_left);
    if (!inline_to) trouble("address", "%llu bytes from the command list go to %#llx, which the GPU was never given", inline_left, at);
}

void inline_word(u32 value) {
    if (!inline_to || !inline_left) return;
    u32 size = (u32)(inline_left < 4 ? inline_left : 4);
    memcpy(inline_to, &value, size);
    inline_to += size, inline_left -= size;
}

void job_begin(u32 value) {
    const u8 *job = cpu_of((u64)value << 8, 0x340);
    static const u64 broken = knob("STAND_BREAK_JOB", 0);
    ++jobs;
    if (!job) return trouble("address", "a job lies at %#llx, which the GPU was never given", (u64)value << 8);
    if (broken && jobs == broken) return channel_stop(13, "the job broken on purpose ran");
    check_job(job);
    job_run(job);
}

void method_run(u32 value) {
    registers[subchannel][method] = value;
    check_method(subchannel, method, value);
    bool pixels = (value & 3) == COUNTER && (value >> 23 & 31) == SAMPLES_PASSED;
    if (subchannel == TO_3D && method == REPORT + 3) report(address_of(TO_3D, REPORT), pixels ? samples_count(draws) : registers[TO_3D][REPORT + 2], value >> 28 & 1);
    if (subchannel == TO_CHANNEL && method == 7 && (value & 31) == 2) report(address_of(TO_CHANNEL, 4), registers[TO_CHANNEL][6], false);
    if ((subchannel == TO_COMPUTE || subchannel == TO_INLINE) && method == LAUNCH) inline_begin();
    if ((subchannel == TO_COMPUTE || subchannel == TO_INLINE) && method == DATA) inline_word(value);
    if (subchannel == TO_COMPUTE && method == SEND_JOB) job_begin(value);
    if (subchannel == TO_COPY && method == COPY) check_copy(value, address_of(TO_COPY, 0x100), address_of(TO_COPY, 0x102));
    if (subchannel == TO_COPY && method == COPY && (value >> 7 & 3) == 3) copy_run();
}

void macro_run(void) {
    static const u64 broken = knob("STAND_BREAK_DRAW", 0);
    u32 number = method;
    if (number == DRAW || number == DRAW_INDEXED) {
        ++draws;
        if (broken && draws == broken) channel_stop(13, "the draw broken on purpose ran");
    }
    check_macro(number, macro);
    macro.clear();
}

void value_take(u32 value) {
    if (subchannel == TO_3D && method >= MACROS) macro.push_back(value);
    else method_run(value);
}

bool word_run(u32 word) {
    if (left) {
        u32 start = method;
        value_take(word);
        --left;
        bool is_macro = subchannel == TO_3D && start >= MACROS;
        if (!is_macro && (mode == 1 || (mode == 5 && first))) ++method;
        first = false;
        if (is_macro && !left) macro_run();
        return true;
    }
    if (!word) return true;
    mode = word >> 29, subchannel = word >> 13 & 7, method = word & 0x1FFF;
    u32 count = word >> 16 & 0x1FFF;
    first = true;
    if ((mode != 1 && mode != 3 && mode != 4 && mode != 5) || subchannel > TO_CHANNEL || subchannel == 5) return false;
    if (mode != 4) return left = count, true;
    value_take(count);
    if (subchannel == TO_3D && method >= MACROS) macro_run();
    return true;
}

void piece_run(const Piece &piece) {
    const u32 *words = (const u32 *)cpu_of(piece.at, piece.count * 4ull);
    if (!words) return trouble("lists", "the memory of %u words of commands at %#llx was taken away before they ran", piece.count, piece.at);
    check_words(piece);
    for (u32 k = 0; k < piece.count && !stopped; ++k) {
        if (word_run(words[k])) continue;
        trouble("lists", "word %u of %u at %#llx, %#x, is not a command", k, piece.count, piece.at, words[k]);
        channel_stop(32, "the command list was refused");
    }
    words_run += piece.count;
}

void *run(void *) {
    static const double each = (double)knob("STAND_PIECE_US", 250) * 1000;
    pthread_setname_np("stand gpu");
    double debt = 0;
    for (;;) {
        if (done == sent) {
            rest(50000);
            continue;
        }
        debt += each;
        if (debt > 1e6) {
            u64 began = now();
            rest((u64)debt);
            debt -= (double)(now() - began);
        }
        if (!stopped) piece_run(ring[done % ROOM]);
        ++done;
    }
}

}

void channel_stop(u32 notice, const char *why) {
    u32 none = 0;
    if (stopped.compare_exchange_strong(none, notice)) say("STAND: %s at draw %llu, job %llu", why, draws, jobs);
}

bool channel_stopped(u32 *notice) {
    *notice = stopped;
    return stopped;
}

void piece_send(u64 at, u32 count, u32 flags) {
    static const bool started = [] {
        pthread_t thread;
        return !pthread_create(&thread, nullptr, run, nullptr);
    }();
    while (started && sent - done >= ROOM) rest(100000);
    Piece &piece = ring[sent % ROOM];
    Mapping where;
    const u32 *words = mapping_of(at, &where) ? (const u32 *)cpu_of(at, count * 4ull) : nullptr;
    piece.at = at, piece.count = count, piece.flags = flags;
    bool lasting = words && strcmp(place_name(at), "game memory");
    piece.sent.assign(words, lasting ? words + count : words);
    ++sent;
}

extern "C" void stand_print(void) {
    say("STAND: %llu draws, %llu jobs, %llu copies, %llu words of commands, %llu pieces wait, %llu troubles, %llu counts of pixels checked", draws, jobs, copies, words_run, (u64)(sent - done), troubles(), samples_checked());
    jobs_print();
}
