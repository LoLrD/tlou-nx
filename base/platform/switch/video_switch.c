#include "host.h"
#include "host_video.h"
#include "settings.h"

#include <libavcodec/avcodec.h>
#include <libavutil/hwcontext.h>
#include <libavutil/pixdesc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WAITING = 16, KEPT = 64, LAST = 8 };

struct HostVideo {
    AVCodecContext *codec;
    AVBufferRef *device;
    AVPacket *packet, *kept[KEPT];
    AVFrame *frame, *plain, *waiting[WAITING];
    uint8_t *chroma;
    size_t chroma_size, kept_count, waiting_count;
    int64_t given;
    bool ending, cut;
};

static void tell(const char *what, int problem) {
    char text[128], reason[64] = "";
    if (problem) av_strerror(problem, reason, sizeof reason);
    host_log(text, (size_t)snprintf(text, sizeof text, "movies: %s %s\n", what, reason));
}

static enum AVPixelFormat choose(AVCodecContext *codec, const enum AVPixelFormat *formats) {
    for (const enum AVPixelFormat *at = formats; *at != AV_PIX_FMT_NONE; ++at) {
        bool unit = av_pix_fmt_desc_get(*at)->flags & AV_PIX_FMT_FLAG_HWACCEL;
        if (codec->hw_device_ctx ? *at == AV_PIX_FMT_NVTEGRA : !unit) return *at;
    }
    return AV_PIX_FMT_NONE;
}

static void codec_open(HostVideo *video) {
    const AVCodec *kind = avcodec_find_decoder(AV_CODEC_ID_H264);
    video->codec = avcodec_alloc_context3(kind);
    video->codec->flags |= AV_CODEC_FLAG_COPY_OPAQUE;
    video->codec->get_format = choose;
    video->codec->hw_device_ctx = video->device ? av_buffer_ref(video->device) : NULL;
    video->codec->thread_count = video->device ? 1 : 3;
    if (video->cut) video->codec->flags |= AV_CODEC_FLAG_OUTPUT_CORRUPT, video->codec->flags2 |= AV_CODEC_FLAG2_SHOW_ALL;
    int problem = avcodec_open2(video->codec, kind, NULL);
    if (problem < 0) tell("the decoder did not open:", problem);
}

HostVideo *host_video_open(uint32_t width, uint32_t height) {
    HostVideo *video = calloc(1, sizeof *video);
    video->packet = av_packet_alloc();
    video->frame = av_frame_alloc();
    video->plain = av_frame_alloc();
    video->given = -1;
    int problem = option(SET_FAST_MOVIES) ? av_hwdevice_ctx_create(&video->device, AV_HWDEVICE_TYPE_NVTEGRA, NULL, NULL, 0) : AVERROR(ENOSYS);
    if (problem < 0) tell("the processor decodes, no video unit:", problem);
    else tell("the video unit decodes", 0);
    codec_open(video);
    return video;
}

static void kept_clear(HostVideo *video) {
    while (video->kept_count) av_packet_free(&video->kept[--video->kept_count]);
    video->cut = false;
}

static void waiting_clear(HostVideo *video) {
    while (video->waiting_count) av_frame_free(&video->waiting[--video->waiting_count]);
}

void host_video_close(HostVideo *video) {
    kept_clear(video);
    waiting_clear(video);
    avcodec_free_context(&video->codec);
    av_buffer_unref(&video->device);
    av_packet_free(&video->packet);
    av_frame_free(&video->frame);
    av_frame_free(&video->plain);
    free(video->chroma);
    free(video);
}

void host_video_reset(HostVideo *video) {
    kept_clear(video);
    waiting_clear(video);
    avcodec_flush_buffers(video->codec);
    video->ending = false;
}

static void kept_drop(HostVideo *video, size_t from, size_t count) {
    for (size_t k = 0; k < count; ++k) av_packet_free(&video->kept[from + k]);
    memmove(&video->kept[from], &video->kept[from + count], (video->kept_count - from - count) * sizeof *video->kept);
    video->kept_count -= count;
}

static void packet_keep(HostVideo *video) {
    if (video->kept_count == KEPT) kept_drop(video, 1, KEPT - LAST), video->cut = true;
    else if (video->cut) kept_drop(video, 1, 1);
    video->kept[video->kept_count++] = av_packet_clone(video->packet);
}

static int heading_size(const AVPacket *packet) {
    for (int at = 0; at + 3 < packet->size; ++at) {
        const uint8_t *here = packet->data + at;
        if (!here[0] && !here[1] && here[2] == 1 && ((here[3] & 31) == 1 || (here[3] & 31) == 5)) return at;
    }
    return packet->size;
}

static void frames_wait(HostVideo *video) {
    while (video->waiting_count < WAITING && avcodec_receive_frame(video->codec, video->frame) >= 0)
        if (video->frame->pts > video->given) video->waiting[video->waiting_count++] = av_frame_clone(video->frame);
}

static void unit_leave(HostVideo *video, const char *what, int problem) {
    tell(what, problem);
    tell(video->cut ? "the processor goes on, the pictures will be broken" : "the processor goes on", 0);
    avcodec_free_context(&video->codec);
    av_buffer_unref(&video->device);
    codec_open(video);
    if (video->cut) av_shrink_packet(video->kept[0], heading_size(video->kept[0]));
    for (size_t k = 0; k < video->kept_count; ++k) {
        avcodec_send_packet(video->codec, video->kept[k]);
        frames_wait(video);
    }
    if (video->ending) avcodec_send_packet(video->codec, NULL);
    kept_clear(video);
}

bool host_video_push(HostVideo *video, const uint8_t *data, size_t size, uint64_t time, uint64_t tag) {
    if (av_new_packet(video->packet, (int)size) < 0) return false;
    memcpy(video->packet->data, data, size);
    video->packet->pts = (int64_t)time;
    video->packet->opaque = (void *)tag;
    if (video->device) packet_keep(video);
    int problem = avcodec_send_packet(video->codec, video->packet);
    av_packet_unref(video->packet);
    if (problem < 0 && video->device) return unit_leave(video, "the video unit refused a frame:", problem), true;
    if (problem < 0) tell("a frame was refused:", problem);
    return problem >= 0 || problem == AVERROR_INVALIDDATA;
}

static const uint8_t *weave(HostVideo *video, const AVFrame *frame) {
    size_t width = (size_t)frame->width / 2, height = (size_t)frame->height / 2, size = width * height * 2;
    if (video->chroma_size < size) {
        free(video->chroma);
        video->chroma = malloc(size);
        video->chroma_size = size;
    }
    for (size_t y = 0; y < height; ++y) {
        const uint8_t *u = frame->data[1] + y * (size_t)frame->linesize[1], *v = frame->data[2] + y * (size_t)frame->linesize[2];
        uint8_t *out = video->chroma + y * width * 2;
        for (size_t x = 0; x < width; ++x) out[2 * x] = u[x], out[2 * x + 1] = v[x];
    }
    return video->chroma;
}

static bool frame_next(HostVideo *video) {
    if (!video->waiting_count) {
        int problem = avcodec_receive_frame(video->codec, video->frame);
        while (problem >= 0 && video->frame->pts <= video->given) problem = avcodec_receive_frame(video->codec, video->frame);
        if (problem >= 0) return true;
        if (!video->device || problem == AVERROR(EAGAIN) || problem == AVERROR_EOF) return false;
        unit_leave(video, "the video unit did not finish a picture:", problem);
        if (!video->waiting_count) return false;
    }
    av_frame_unref(video->frame);
    av_frame_move_ref(video->frame, video->waiting[0]);
    av_frame_free(&video->waiting[0]);
    memmove(&video->waiting[0], &video->waiting[1], --video->waiting_count * sizeof *video->waiting);
    return true;
}

static const AVFrame *frame_plain(HostVideo *video) {
    if (video->frame->format != AV_PIX_FMT_NVTEGRA) return video->frame;
    av_frame_unref(video->plain);
    int problem = av_hwframe_transfer_data(video->plain, video->frame, 0);
    if (problem >= 0) return video->plain;
    unit_leave(video, "a picture of the video unit was not read:", problem);
    return NULL;
}

bool host_video_pull(HostVideo *video, bool rest, void (*take)(const HostPicture *picture, void *context), void *context) {
    if (rest && !video->ending) {
        avcodec_send_packet(video->codec, NULL);
        video->ending = true;
    }
    const AVFrame *frame = NULL;
    while (!frame) {
        if (!frame_next(video)) return false;
        frame = frame_plain(video);
    }
    if (video->given < 0) tell("the first picture is ready", 0);
    video->given = video->frame->pts;
    bool woven = frame->format == AV_PIX_FMT_NV12;
    HostPicture picture = {(uint32_t)video->frame->width, (uint32_t)video->frame->height, frame->data[0], woven ? frame->data[1] : weave(video, frame),
                           (size_t)frame->linesize[0], woven ? (size_t)frame->linesize[1] : (size_t)frame->width, (uint64_t)video->frame->pts, (uint64_t)video->frame->opaque};
    take(&picture, context);
    av_frame_unref(video->frame);
    return true;
}
