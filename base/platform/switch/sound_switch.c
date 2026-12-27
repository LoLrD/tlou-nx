#include "host.h"
#include "memory_switch.h"

#include <malloc.h>
#include <switch.h>

enum { BUFFERS = 6, ROOM = 0x2000 };

static AudioOutBuffer buffers[BUFFERS];
static uint32_t next, queued;
static bool ready;

static bool begin(void) {
    static bool tried;
    if (tried) return ready;
    tried = true;
    if (R_FAILED(audoutInitialize()) || R_FAILED(audoutStartAudioOut())) return false;
    for (uint32_t k = 0; k < BUFFERS; ++k) {
        buffers[k].buffer = memalign(0x1000, ROOM);
        if (!buffers[k].buffer) {
            while (k) free(buffers[--k].buffer);
            audoutStopAudioOut();
            audoutExit();
            return false;
        }
        buffers[k].buffer_size = ROOM;
    }
    return ready = true;
}

static int16_t level(float value) { return (int16_t)(value > 1 ? 32767 : value < -1 ? -32767 : value * 32767); }

bool host_sound(const void *samples, uint32_t count, uint32_t channels, bool real) {
    if (count * 4 > ROOM || !begin()) return false;
    switch_movies_wait();
    if (queued == BUFFERS) {
        AudioOutBuffer *released = NULL;
        u32 number = 0;
        if (R_FAILED(audoutWaitPlayFinish(&released, &number, 100000000)) || !number) return false;
        queued -= number;
    }
    AudioOutBuffer *buffer = &buffers[next % BUFFERS];
    int16_t *out = buffer->buffer;
    uint32_t right = channels > 1;
    for (uint32_t k = 0; k < count; ++k) {
        const uint32_t at = k * channels;
        if (real) {
            const float *in = samples;
            float left = in[at], other = in[at + right];
            if (channels == 8) {
                float centre = in[at + 2] * 0.7f;
                left += centre + (in[at + 4] + in[at + 6]) * 0.5f;
                other += centre + (in[at + 5] + in[at + 7]) * 0.5f;
            }
            out[2 * k] = level(left);
            out[2 * k + 1] = level(other);
        } else {
            const int16_t *in = samples;
            out[2 * k] = in[at];
            out[2 * k + 1] = in[at + right];
        }
    }
    buffer->data_size = count * 4;
    buffer->data_offset = 0;
    armDCacheFlush(out, count * 4);
    if (R_FAILED(audoutAppendAudioOutBuffer(buffer))) return false;
    ++next;
    ++queued;
    return true;
}
