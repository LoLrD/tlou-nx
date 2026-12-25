#include "stand.h"

#include <deque>

extern "C" {
void gpu_label_write(u64 at, u32 kind, u64 value);
void dk_render_samples(u64 to);
void stand_label_write(u64 at, u32 kind, u64 value);
void render_samples(u64 to);
}

namespace {

constexpr u32 LABEL = 8;
constexpr u64 READY = 1ull << 63, WAITING_MOST = 4096;

std::mutex guard;
std::deque<u64> asked, counted;
u64 checked;

}

u64 samples_count(u64 draws) {
    std::lock_guard hold(guard);
    counted.push_back(draws);
    return draws;
}

u64 samples_checked(void) {
    std::lock_guard hold(guard);
    return checked;
}

void render_samples(u64 to) {
    {
        std::lock_guard hold(guard);
        asked.push_back(to);
        if (asked.size() == WAITING_MOST) trouble("samples", "%llu counts of pixels were asked for and never came", WAITING_MOST);
    }
    dk_render_samples(to);
}

void stand_label_write(u64 at, u32 kind, u64 value) {
    gpu_label_write(at, kind, value);
    if (kind != LABEL) return;
    std::lock_guard hold(guard);
    if (asked.empty() || counted.empty()) return trouble("samples", "a count of pixels came to %#llx before the GPU counted", at);
    u64 to = asked.front(), number = counted.front(), found = *(const u64 *)to;
    asked.pop_front(), counted.pop_front(), ++checked;
    if (found != (number | READY)) trouble("samples", "the game waits for the count of pixels %llu at %#llx and finds %#llx there, the port wrote to %#llx", number, to, found, at);
}
