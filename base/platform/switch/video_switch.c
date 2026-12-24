#include "host.h"
#include "host_video.h"
#include "settings.h"

#include <libavcodec/avcodec.h>
#include <libavutil/hwcontext.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct HostVideo {
    AVCodecContext *codec;
    AVBufferRef *device;
    AVPacket *packet;
    AVFrame *frame, *plain;
    uint8_t *chroma;
    size_t chroma_size;
    bool ending;
};

static void tell(const char *what, int problem) {
    char text[128], reason[64] = "";
    if (problem) av_strerror(problem, reason, sizeof reason);
    host_log(text, (size_t)snprintf(text, sizeof text, "movies: %s %s\n", what, reason));
}

static enum AVPixelFormat choose(AVCodecContext *codec, const enum AVPixelFormat *formats) {
    for (const enum AVPixelFormat *at = formats; *at != AV_PIX_FMT_NONE; ++at)
        if (*at == AV_PIX_FMT_NVTEGRA && codec->hw_device_ctx) return *at;
    return formats[0];
}

HostVideo *host_video_open(uint32_t width, uint32_t height) {
    HostVideo *video = calloc(1, sizeof *video);
    const AVCodec *kind = avcodec_find_decoder(AV_CODEC_ID_H264);
    video->codec = avcodec_alloc_context3(kind);
    video->packet = av_packet_alloc();
    video->frame = av_frame_alloc();
    video->plain = av_frame_alloc();
    video->codec->flags |= AV_CODEC_FLAG_COPY_OPAQUE;
    video->codec->get_format = choose;
    int problem = option(SET_FAST_MOVIES) ? av_hwdevice_ctx_create(&video->device, AV_HWDEVICE_TYPE_NVTEGRA, NULL, NULL, 0) : AVERROR(ENOSYS);
    if (problem < 0) {
        tell("the processor decodes, no video unit:", problem);
        video->codec->thread_count = 3;
    } else {
        tell("the video unit decodes", 0);
        video->codec->hw_device_ctx = av_buffer_ref(video->device);
        video->codec->thread_count = 1;
    }
    problem = avcodec_open2(video->codec, kind, NULL);
    if (problem < 0) tell("the decoder did not open:", problem);
    return video;
}

void host_video_close(HostVideo *video) {
    avcodec_free_context(&video->codec);
    av_buffer_unref(&video->device);
    av_packet_free(&video->packet);
    av_frame_free(&video->frame);
    av_frame_free(&video->plain);
    free(video->chroma);
    free(video);
}

void host_video_reset(HostVideo *video) {
    avcodec_flush_buffers(video->codec);
    video->ending = false;
}

bool host_video_push(HostVideo *video, const uint8_t *data, size_t size, uint64_t time, uint64_t tag) {
    if (av_new_packet(video->packet, (int)size) < 0) return false;
    memcpy(video->packet->data, data, size);
    video->packet->pts = (int64_t)time;
    video->packet->opaque = (void *)tag;
    int problem = avcodec_send_packet(video->codec, video->packet);
    av_packet_unref(video->packet);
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

bool host_video_pull(HostVideo *video, bool rest, void (*take)(const HostPicture *picture, void *context), void *context) {
    if (rest && !video->ending) {
        avcodec_send_packet(video->codec, NULL);
        video->ending = true;
    }
    if (avcodec_receive_frame(video->codec, video->frame) < 0) return false;
    AVFrame *frame = video->frame;
    if (frame->format == AV_PIX_FMT_NVTEGRA) {
        av_frame_unref(video->plain);
        int problem = av_hwframe_transfer_data(video->plain, video->frame, 0);
        if (problem < 0) return tell("a picture was not read back:", problem), false;
        frame = video->plain;
    }
    bool woven = frame->format == AV_PIX_FMT_NV12;
    HostPicture picture = {(uint32_t)video->frame->width, (uint32_t)video->frame->height, frame->data[0], woven ? frame->data[1] : weave(video, frame),
                           (size_t)frame->linesize[0], woven ? (size_t)frame->linesize[1] : (size_t)frame->width, (uint64_t)video->frame->pts, (uint64_t)video->frame->opaque};
    take(&picture, context);
    av_frame_unref(video->frame);
    return true;
}
