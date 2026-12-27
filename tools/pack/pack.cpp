#include <algorithm>
#include <atomic>
#include <charconv>
#include <cstdio>
#include <cstring>
#include <lz4.h>
#include <lz4hc.h>
#include <string>
#include <thread>
#include <vector>

#include "platform/packed.h"

constexpr size_t BLOCK = 256 << 10;
constexpr int LEVEL = 9;

int main(int count, char **arguments) {
    if (count < 4) return fprintf(stderr, "pack IN OUT THREADS\n"), 2;
    unsigned requested = 0;
    const char *end = arguments[3] + strlen(arguments[3]);
    auto parsed = std::from_chars(arguments[3], end, requested);
    if (parsed.ec != std::errc{} || parsed.ptr != end || !requested)
        return fprintf(stderr, "THREADS must be a positive integer\n"), 2;
    unsigned cores = std::thread::hardware_concurrency();
    const size_t threads = cores ? std::min(requested, cores) : requested;
    FILE *in = fopen(arguments[1], "rb"), *out = fopen(arguments[2], "wb");
    if (!in || !out) return perror("open"), 1;
    if (fseeko(in, 0, SEEK_END)) return perror("seek"), 1;
    off_t length = ftello(in);
    if (length < 0 || fseeko(in, 0, SEEK_SET)) return perror("size"), 1;
    uint64_t size = (uint64_t)length, stored = 0;
    if (size > (uint64_t)UINT32_MAX * BLOCK) return fprintf(stderr, "too many blocks\n"), 1;
    PackedHead head = {{}, PACKED_LZ4, BLOCK, size, (uint32_t)((size + BLOCK - 1) / BLOCK), 0};
    memcpy(head.mark, PACKED_MARK, sizeof head.mark);
    if (fwrite(&head, sizeof head, 1, out) != 1) return perror("header"), 1;
    std::vector<uint32_t> sizes;
    sizes.reserve(head.count);
    const size_t batch = std::min<uint64_t>(threads * 16ULL, head.count);
    std::vector<std::vector<char>> plain(batch, std::vector<char>(BLOCK)), packed(plain.size(), std::vector<char>((size_t)LZ4_compressBound(BLOCK)));
    std::vector<size_t> lengths(plain.size()), results(plain.size());
    std::vector<std::vector<char>> checks(std::min(threads, batch), std::vector<char>(BLOCK));
    while (sizes.size() < head.count) {
        size_t filled = std::min(batch, head.count - sizes.size());
        for (size_t k = 0; k < filled; ++k) {
            lengths[k] = std::min<uint64_t>(BLOCK, size - (sizes.size() + k) * BLOCK);
            if (fread(plain[k].data(), 1, lengths[k], in) != lengths[k])
                return fprintf(stderr, "short read of %s\n", arguments[1]), 1;
        }
        std::atomic<size_t> next = 0;
        std::atomic<bool> broken = false;
        auto work = [&](size_t id) {
            auto &check = checks[id];
            for (size_t k; (k = next++) < filled;) {
                int made = LZ4_compress_HC(plain[k].data(), packed[k].data(), (int)lengths[k], (int)packed[k].size(), LEVEL);
                results[k] = made > 0 && (size_t)made < lengths[k] ? (size_t)made : lengths[k];
                if (results[k] == lengths[k]) continue;
                if (LZ4_decompress_safe(packed[k].data(), check.data(), made, (int)BLOCK) != (int)lengths[k] || memcmp(check.data(), plain[k].data(), lengths[k])) broken = true;
            }
        };
        std::vector<std::thread> workers;
        for (size_t k = 0; k < std::min(threads, filled); ++k) workers.emplace_back(work, k);
        for (std::thread &worker : workers) worker.join();
        if (broken) return fprintf(stderr, "a block does not unpack to itself\n"), 1;
        for (size_t k = 0; k < filled; ++k) {
            const char *data = results[k] == lengths[k] ? plain[k].data() : packed[k].data();
            if (fwrite(data, 1, results[k], out) != results[k]) return perror("write"), 1;
            sizes.push_back((uint32_t)results[k]);
            stored += results[k];
        }
    }
    PackedFoot foot = {sizeof head + stored, {}};
    memcpy(foot.mark, PACKED_END, sizeof foot.mark);
    if (fgetc(in) != EOF || ferror(in)) return fprintf(stderr, "input changed or could not be read\n"), 1;
    if (fwrite(sizes.data(), 4, sizes.size(), out) != sizes.size() || fwrite(&foot, sizeof foot, 1, out) != 1 || fclose(out))
        return fprintf(stderr, "the output is not whole\n"), 1;
    printf("%6.2f %% %s\n", 100.0 * (double)stored / (double)std::max<uint64_t>(size, 1), arguments[1]);
    return 0;
}
