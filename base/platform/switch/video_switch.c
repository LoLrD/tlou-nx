#include "host_video.h"

#include <stdlib.h>
#include <string.h>

enum { WAITING = 32, DELAY = 4 };

struct HostVideo {
    uint32_t width, height, count;
    struct {
        uint64_t time, tag;
    } waiting[WAITING];
    uint8_t black[2][4096];
};

HostVideo *host_video_open(uint32_t width, uint32_t height) {
    HostVideo *video = calloc(1, sizeof *video);
    video->width = width;
    video->height = height;
    memset(video->black[0], 16, sizeof video->black[0]);
    memset(video->black[1], 128, sizeof video->black[1]);
    return video;
}
void host_video_close(HostVideo *video) { free(video); }
void host_video_reset(HostVideo *video) { video->count = 0; }

bool host_video_push(HostVideo *video, const uint8_t *data, size_t size, uint64_t time, uint64_t tag) {
    if (video->count == WAITING) return false;
    video->waiting[video->count].time = time;
    video->waiting[video->count++].tag = tag;
    return true;
}

bool host_video_pull(HostVideo *video, bool rest, void (*take)(const HostPicture *picture, void *context), void *context) {
    if (!video->count || (!rest && video->count <= DELAY)) return false;
    uint32_t first = 0;
    for (uint32_t k = 1; k < video->count; ++k)
        if (video->waiting[k].time < video->waiting[first].time) first = k;
    HostPicture picture = {video->width, video->height, video->black[0], video->black[1], 0, 0, video->waiting[first].time, video->waiting[first].tag};
    video->waiting[first] = video->waiting[--video->count];
    take(&picture, context);
    return true;
}
