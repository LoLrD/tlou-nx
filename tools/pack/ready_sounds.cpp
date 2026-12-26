#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <thread>
#include <vector>

#include "platform/ready_sound.h"
extern "C" {
#include "third_party/atrac9/libatrac9.h"
}

constexpr uint32_t PAST = 32, ANCHOR_STEP = 64, SHIFTS = 13, TRIED = 3, SPIKE = 4;

struct Coming {
    uint32_t config, size, pieces;
};

struct Made {
    ReadySound about;
    std::vector<uint64_t> prints;
    std::vector<uint8_t> data;
};

struct Choice {
    int64_t error = INT64_MAX;
    uint8_t about = 0, codes[READY_STEPS] = {};
    int last[2] = {};
};

static int step(int code, int shift, int first, int second, uint32_t filter) {
    int sum = code * (1 << (shift + READY_BITS)) + first * ready_filters[0][filter] + second * ready_filters[1][filter];
    return std::clamp((sum + (1 << (READY_BITS - 1))) >> READY_BITS, INT16_MIN, INT16_MAX);
}

static void try_block(const int16_t *want, const int *last, uint32_t filter, int shift, Choice &best) {
    Choice made;
    made.error = 0;
    int first = last[0], second = last[1];
    int64_t spike = 0;
    for (uint32_t k = 0; k < READY_STEPS && made.error < best.error; ++k) {
        int rest = want[k] - step(0, 0, first, second, filter);
        int code = std::clamp((rest + (1 << shift >> 1)) >> shift, -8, 7), got = step(code, shift, first, second, filter);
        int64_t off = want[k] - got;
        made.error += off * off;
        spike = std::max(spike, off * off);
        made.codes[k] = (uint8_t)(code & 15);
        second = first, first = got;
    }
    made.error += spike * SPIKE;
    if (made.error >= best.error) return;
    made.about = (uint8_t)(filter << 4 | (uint32_t)shift);
    made.last[0] = first, made.last[1] = second;
    best = made;
}

static int shift_for(const int16_t *want, const int *last, uint32_t filter) {
    int first = last[0], second = last[1], most = 0;
    for (uint32_t k = 0; k < READY_STEPS; ++k) {
        most = std::max(most, abs(want[k] - step(0, 0, first, second, filter)));
        second = first, first = want[k];
    }
    int shift = 0;
    while (shift < (int)SHIFTS - 1 && most > 7 << shift) ++shift;
    return shift;
}

static Choice best_block(const int16_t *want, const int *last) {
    Choice best;
    for (uint32_t filter = 0; filter < READY_FILTERS; ++filter) {
        int shift = shift_for(want, last, filter);
        for (int less = 0; less < (int)TRIED && shift - less >= 0; ++less) try_block(want, last, filter, shift - less, best);
    }
    return best;
}

static void piece_make(const int16_t *sound, uint32_t channels, const int16_t *before, ReadyPiece *piece) {
    uint32_t steps = READY_SAMPLES * channels / READY_LANES;
    uint8_t *blocks = (uint8_t *)(piece + 1);
    memset(blocks, 0, ready_blocks(channels) * READY_BLOCK);
    for (uint32_t lane = 0; lane < READY_LANES; ++lane) {
        uint32_t channel = lane % channels, start = lane / channels * steps;
        std::vector<int16_t> want(steps);
        for (uint32_t k = 0; k < steps; ++k) want[k] = sound[(start + k) * channels + channel];
        int last[2] = {start ? sound[(start - 1) * channels + channel] : before[channels + channel], start ? sound[(start - 2) * channels + channel] : before[channel]};
        piece->before[0][lane] = (int16_t)last[0], piece->before[1][lane] = (int16_t)last[1];
        for (uint32_t block = 0; block < steps / READY_STEPS; ++block) {
            Choice best = best_block(&want[block * READY_STEPS], last);
            uint8_t *at = blocks + block * READY_BLOCK;
            at[lane] = best.about;
            for (uint32_t k = 0; k < READY_STEPS; ++k) at[READY_LANES + k * READY_LANES / 2 + lane / 2] |= (uint8_t)(best.codes[k] << (lane % 2 * 4));
            memcpy(last, best.last, sizeof last);
        }
    }
}

static bool sound_make(const Coming &coming, const std::vector<uint8_t> &packed, Made &made) {
    void *decoder = Atrac9GetHandle();
    Atrac9CodecInfo about;
    uint8_t config[4];
    memcpy(config, &coming.config, sizeof config);
    bool good = !Atrac9InitDecoder(decoder, config) && !Atrac9GetCodecInfo(decoder, &about) && about.superframeSize == (int)coming.size && about.framesInSuperframe == READY_FRAMES &&
                about.frameSamples * about.framesInSuperframe == READY_SAMPLES && (about.channels == 1 || about.channels == 2 || about.channels == 4);
    uint32_t channels = good ? (uint32_t)about.channels : 1, size = ready_piece_size(channels);
    std::vector<int16_t> sound(READY_SAMPLES * channels), before(2 * channels);
    std::vector<uint8_t> input(coming.size + PAST);
    made.about = {0, coming.pieces, size, coming.config, (uint16_t)coming.size, (uint16_t)channels};
    made.data.resize((size_t)size * coming.pieces);
    for (uint32_t k = 0; k < coming.pieces && good; ++k) {
        memcpy(input.data(), &packed[(size_t)k * coming.size], coming.size);
        ReadyPiece *piece = (ReadyPiece *)&made.data[(size_t)k * size];
        uint32_t at = 0;
        for (uint32_t frame = 0; frame < READY_FRAMES && good; ++frame) {
            int used = 0;
            good = !Atrac9Decode(decoder, &input[at], &sound[frame * (uint32_t)about.frameSamples * channels], &used) && !Atrac9AddsNoise(decoder);
            piece->used[frame] = (uint16_t)used;
            at += (uint32_t)used;
        }
        if (!good) break;
        uint64_t print = ready_mix(coming.config, input.data(), coming.size);
        made.prints.push_back(print);
        piece->print = (uint32_t)(print >> 32);
        piece_make(sound.data(), channels, before.data(), piece);
        piece->sum = (uint32_t)(ready_mix(0, piece->used, size - (uint32_t)offsetof(ReadyPiece, used)) >> 32);
        memcpy(before.data(), &sound[(READY_SAMPLES - 2) * channels], 2 * channels * sizeof(int16_t));
    }
    Atrac9ReleaseHandle(decoder);
    return good;
}

static std::vector<ReadyAnchor> anchors_of(const std::vector<std::vector<uint64_t>> &prints) {
    std::map<uint64_t, uint32_t> met;
    for (const auto &sound : prints)
        for (uint64_t print : sound) ++met[print];
    std::vector<ReadyAnchor> anchors;
    for (uint32_t sound = 0; sound < prints.size(); ++sound)
        for (uint32_t k = 0; k < prints[sound].size();) {
            while (k < prints[sound].size() && met[prints[sound][k]] > 1) ++k;
            if (k == prints[sound].size()) break;
            anchors.push_back({prints[sound][k], sound, k});
            k = (k / ANCHOR_STEP + 1) * ANCHOR_STEP;
        }
    std::sort(anchors.begin(), anchors.end(), [](const ReadyAnchor &a, const ReadyAnchor &b) { return a.print < b.print; });
    return anchors;
}

int main(int count, char **arguments) {
    if (count < 3) return fprintf(stderr, "ready_sounds OUT THREADS < SOUNDS\n"), 2;
    FILE *out = fopen(arguments[1], "wb");
    if (!out) return perror("open"), 1;
    size_t threads = (size_t)std::max(1, atoi(arguments[2]));
    ReadyHead head = {{}, READY_VERSION, 0, 0, 0, 0, 0};
    memcpy(head.mark, READY_MARK, sizeof head.mark);
    fwrite(&head, sizeof head, 1, out);
    uint64_t at = sizeof head;
    std::vector<ReadySound> sounds;
    std::vector<std::vector<uint64_t>> prints;
    for (bool more = true; more;) {
        std::vector<Coming> coming;
        std::vector<std::vector<uint8_t>> packed;
        for (Coming next; coming.size() < threads * 2 && (more = fread(&next, sizeof next, 1, stdin) == 1);) {
            packed.emplace_back((size_t)next.size * next.pieces);
            if (fread(packed.back().data(), 1, packed.back().size(), stdin) != packed.back().size()) return fprintf(stderr, "a sound is cut\n"), 1;
            coming.push_back(next);
        }
        std::vector<Made> made(coming.size());
        std::vector<char> good(coming.size());
        std::atomic<size_t> next = 0;
        auto work = [&] {
            for (size_t k; (k = next++) < coming.size();) good[k] = sound_make(coming[k], packed[k], made[k]);
        };
        std::vector<std::thread> workers;
        for (size_t k = 0; k < threads; ++k) workers.emplace_back(work);
        for (std::thread &worker : workers) worker.join();
        for (size_t k = 0; k < made.size(); ++k) {
            if (!good[k]) continue;
            made[k].about.at = at;
            at += made[k].data.size();
            if (fwrite(made[k].data.data(), 1, made[k].data.size(), out) != made[k].data.size()) return perror("write"), 1;
            sounds.push_back(made[k].about);
            prints.push_back(std::move(made[k].prints));
        }
        printf("%zu sounds, %llu MB\n", sounds.size(), (unsigned long long)at >> 20);
        fflush(stdout);
    }
    std::vector<ReadyAnchor> anchors = anchors_of(prints);
    head.sounds = (uint32_t)sounds.size(), head.anchors = (uint32_t)anchors.size(), head.list = at;
    head.sum = ready_mix(ready_mix(0, sounds.data(), (uint32_t)(sounds.size() * sizeof(ReadySound))), anchors.data(), (uint32_t)(anchors.size() * sizeof(ReadyAnchor)));
    bool whole = !sounds.empty() && fwrite(sounds.data(), sizeof(ReadySound), sounds.size(), out) == sounds.size() && fwrite(anchors.data(), sizeof(ReadyAnchor), anchors.size(), out) == anchors.size();
    whole = whole && !fseeko(out, 0, SEEK_SET) && fwrite(&head, sizeof head, 1, out) == 1 && !fclose(out);
    if (!whole) return fprintf(stderr, "the output is not whole\n"), 1;
    printf("%u sounds, %u anchors\n", head.sounds, head.anchors);
    return 0;
}
