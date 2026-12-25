#pragma once

#include <deko3d.h>
#include <switch.h>

#include <mutex>
#include <vector>

extern "C" {
#include "host.h"
void say(const char *format, ...);
}
#include "memory_switch.h"
#include "programs.h"
#include "settings.h"

enum Subchannel { TO_3D, TO_COMPUTE, TO_INLINE, TO_2D, TO_COPY, TO_CHANNEL = 6 };

struct Mapping {
    u64 gpu;
    u8 *cpu;
    u64 size;
    bool cached, fixed;
    u32 kind;
};

struct Piece {
    u64 at;
    u32 count, flags;
    std::vector<u32> sent;
};

extern u32 registers[8][0x2000];
extern u64 frames_shown;

u64 knob(const char *name, u64 usual);
void trouble(const char *kind, const char *format, ...) __attribute__((format(printf, 2, 3)));
u64 troubles(void);

bool mapping_of(u64 at, Mapping *out);
u8 *cpu_of(u64 at, u64 size);
u64 address_of(u32 subchannel, u32 first);
bool reserved(u64 at);
u32 kind_of(u64 at);
bool rereads(const Found &found);
const char *place_name(u64 at);

void piece_send(u64 at, u32 count, u32 flags);
void channel_stop(u32 notice, const char *why);
bool channel_stopped(u32 *notice);

void check_words(const Piece &piece);
void check_method(u32 subchannel, u32 method, u32 value);
void check_macro(u32 macro, const std::vector<u32> &values);
void check_range(const char *what, u64 at, u64 size);
void check_job(const u8 *job);
void check_copy(u32 how, u64 from, u64 to);
u64 samples_count(u64 draws);
u64 samples_checked(void);

void job_run(const u8 *job);
void jobs_print(void);
