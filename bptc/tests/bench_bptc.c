// Decode throughput bench (not a test; run.sh skips it). Goal: numbers for what the BPTC path
// costs per texture, single-threaded. Method: a 2048x2048 random image per format, best of
// BENCH_REPEATS, Mesa's image decoder vs ours; then BC7 per mode, image and block-decode alone,
// since real encoders lean on modes 1, 5 and 6. Parallel decode is the caller's to add: the
// per-block decode is pure.
// Build: cc -std=c11 -O2 -I .. -I oracle bench_bptc.c

// strict -std=c11 hides POSIX on glibc unless a level is requested: this file needs
// clock_gettime (POSIX) and the Mesa oracle needs ffs (visible under glibc's default source,
// which a bare _POSIX_C_SOURCE define switches off). _DEFAULT_SOURCE exposes both; macOS
// declares everything regardless
#define _DEFAULT_SOURCE

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include <time.h>

#include "bptc_image.h"

#include "mesa_oracle.h"

#define BENCH_SIZE 2048
#define BENCH_REPEATS 5
#define BENCH_FORMAT_COUNT 2
#define BC7_MODE_COUNT 8
#define BC7_ROW_BYTES 16U  // a packed 4x4 RGBA8 block
#define HALF_TEXEL_BYTES 8
#define SECONDS_PER_NANOSECOND 1e-9
#define PIXELS_PER_MEGAPIXEL 1e6
#define SECONDS_UNSET 1e30  // longer than any run, so the first one always wins
#define CHECKSUM_TEXEL_MASK 63U  // any texel of the 64 bytes; the read only defeats dead-code removal
#define CHECKSUM_NEVER 0xffffffffU

// xorshift64 with a fixed seed, so runs are comparable; any nonzero seed works
#define RANDOM_SEED 0x9e3779b97f4a7c15ULL
#define XORSHIFT_A 13U
#define XORSHIFT_B 7U
#define XORSHIFT_C 17U
#define RANDOM_TOP_BYTE_SHIFT 56U

static uint64_t rngState = RANDOM_SEED;

static uint64_t nextRandom(void) {
    rngState ^= rngState << XORSHIFT_A;
    rngState ^= rngState >> XORSHIFT_B;
    rngState ^= rngState << XORSHIFT_C;
    return rngState;
}

static double nowSeconds(void) {
    struct timespec time;
    if (clock_gettime(CLOCK_MONOTONIC, &time) != 0) {
        abort();  // no monotonic clock means no numbers worth printing
    }
    return (double)time.tv_sec + ((double)time.tv_nsec * SECONDS_PER_NANOSECOND);
}

typedef enum Decoder { MESA, OURS } Decoder;

static const char* decoderNames[] = {"mesa", "ours-1"};

static void decodeOnce(Decoder decoder, int bcN, const uint8_t* source, uint8_t* target) {
    const int blockRow = (BENCH_SIZE / 4) * BPTC_BLOCK_BYTES;
    if (decoder == MESA) {
        if (bcN == 7) {
            mesaDecodeBC7Image(BENCH_SIZE, BENCH_SIZE, source, blockRow, target, BENCH_SIZE * 4);
        } else {
            mesaDecodeBC6HImage(BENCH_SIZE, BENCH_SIZE, source, blockRow, (uint16_t*)target,
                                BENCH_SIZE * HALF_TEXEL_BYTES, false);
        }
        return;
    }
    if (bcN == 7) {
        BPTCImage_decodeBC7(source, target, BENCH_SIZE, BENCH_SIZE);
    } else {
        BPTCImage_decodeBC6H(source, target, BENCH_SIZE, BENCH_SIZE, false);
    }
}

// best-of-N MPix/s for one decoder on one prepared image
static double measure(Decoder decoder, int bcN, const uint8_t* source, uint8_t* target) {
    double best = SECONDS_UNSET;
    for (int repeat = 0; repeat < BENCH_REPEATS; repeat++) {
        const double start = nowSeconds();
        decodeOnce(decoder, bcN, source, target);
        const double elapsed = nowSeconds() - start;
        if (elapsed < best) {
            best = elapsed;
        }
    }
    assert(best > 0);
    return (double)BENCH_SIZE * BENCH_SIZE / best / PIXELS_PER_MEGAPIXEL;
}

// block decode alone, no image placement: separates decoder cost from the store path
static double measureBlocks(bool mesa, const uint8_t* source, size_t blocks) {
    double best = SECONDS_UNSET;
    uint32_t checksum = 0;
    for (int repeat = 0; repeat < BENCH_REPEATS; repeat++) {
        uint8_t texels[BPTC_TEXELS * 4];
        const double start = nowSeconds();
        for (size_t blockIndex = 0; blockIndex < blocks; blockIndex++) {
            const uint8_t* block = source + (blockIndex * BPTC_BLOCK_BYTES);
            if (mesa) {
                mesaDecodeBC7Block(4, 4, block, texels, BC7_ROW_BYTES);
            } else {
                BPTCDecoder_decodeBC7Block(block, texels, BC7_ROW_BYTES);
            }
            checksum += texels[blockIndex & CHECKSUM_TEXEL_MASK];
        }
        const double elapsed = nowSeconds() - start;
        if (elapsed < best) {
            best = elapsed;
        }
    }
    // keeps the loop from being optimized away
    if (checksum == CHECKSUM_NEVER) {
        (void)printf("checksum %u\n", checksum);
    }
    return (double)blocks * BPTC_TEXELS / best / PIXELS_PER_MEGAPIXEL;
}

static void fillRandom(uint8_t* bytes, size_t count) {
    for (size_t i = 0; i < count; i++) {
        bytes[i] = (uint8_t)(nextRandom() >> RANDOM_TOP_BYTE_SHIFT);
    }
}

int main(void) {
    const size_t blocks = (size_t)(BENCH_SIZE / 4) * (BENCH_SIZE / 4);
    const size_t sourceSize = blocks * BPTC_BLOCK_BYTES;
    const size_t targetSize = (size_t)BENCH_SIZE * BENCH_SIZE * HALF_TEXEL_BYTES;
    uint8_t* source = malloc(sourceSize);
    uint8_t* target = malloc(targetSize);
    assert(source != NULL && target != NULL);

    (void)printf("bench %dx%d best of %d, MPix/s, single-threaded\n", BENCH_SIZE, BENCH_SIZE,
                 BENCH_REPEATS);
    const int formats[BENCH_FORMAT_COUNT] = {6, 7};  // BC6H unsigned, BC7
    for (int formatIndex = 0; formatIndex < BENCH_FORMAT_COUNT; formatIndex++) {
        const int bcN = formats[formatIndex];
        fillRandom(source, sourceSize);
        for (int decoder = MESA; decoder <= OURS; decoder++) {
            (void)printf("BC%dH %-7s %8.1f\n", bcN, decoderNames[decoder],
                         measure((Decoder)decoder, bcN, source, target));
        }
    }

    // per-mode BC7: the cost spread a real texture lands somewhere inside
    for (uint32_t mode = 0; mode < BC7_MODE_COUNT; mode++) {
        fillRandom(source, sourceSize);
        for (size_t blockIndex = 0; blockIndex < blocks; blockIndex++) {
            uint8_t* first = source + (blockIndex * BPTC_BLOCK_BYTES);
            *first = (uint8_t)((*first & ~((2U << mode) - 1)) | (1U << mode));
        }
        (void)printf("BC7 mode %u image mesa %7.1f ours-1 %7.1f  block mesa %7.1f ours %7.1f\n",
                     mode, measure(MESA, 7, source, target), measure(OURS, 7, source, target),
                     measureBlocks(true, source, blocks), measureBlocks(false, source, blocks));
    }

    free(source);
    free(target);
    return 0;
}
