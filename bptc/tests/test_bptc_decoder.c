// Host test for the BC6H/BC7 decoders. Goal: the whole-block BPTC decode is bit-exact with
// Mesa's per-texel reference, and the whole-image path places and clips blocks correctly.
// Method: differential against tests/oracle (Mesa 26.2.6) on tables, every mode with
// fixed-seed random payloads, and whole images of awkward sizes through bptc_image.h.

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#include <string.h>

#include "bptc_image.h"

#include "mesa_oracle.h"

#define BLOCKS_PER_MODE 20000
#define BC6H_BLOCKS_PER_PREFIX (BLOCKS_PER_MODE / 8)  // 32 prefixes x 2 signs, same total
#define BC6H_MODE_PREFIXES 32U
#define BC6H_MODE_PREFIX_MASK 31U
#define BC7_ROW_BYTES 16U   // a packed 4x4 RGBA8 block
#define BC6H_ROW_BYTES 32U  // a packed 4x4 RGBA16F block
#define HALF_TEXEL_BYTES 8
#define ARRAY_COUNT_BC7 ((int)(sizeof(bc7Modes) / sizeof(bc7Modes[0])))
#define ARRAY_COUNT_BC6H ((int)(sizeof(bc6hModes) / sizeof(bc6hModes[0])))

static int failures = 0;

// a function, not an if in the macro, so each CHECK doesn't add to its caller's complexity
static void check(bool passed, const char* expression, int line) {
    if (!passed) {
        (void)fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, line, expression);
        failures++;
    }
}

// one report per test, not one per texel: a broken mode would otherwise print 20000 lines
static void checkOnce(bool passed, bool* reported, const char* expression, int line) {
    assert(reported != NULL);
    if (!passed && !*reported) {
        check(false, expression, line);
        *reported = true;
    }
}

#define CHECK(condition) check((condition), #condition, __LINE__)
#define CHECK_ONCE(condition, reported) checkOnce((condition), &(reported), #condition, __LINE__)

// xorshift64 with a fixed seed, so a failure reproduces; any nonzero seed works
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

static void randomBytes(uint8_t* bytes, size_t count) {
    for (size_t i = 0; i < count; i++) {
        bytes[i] = (uint8_t)(nextRandom() >> RANDOM_TOP_BYTE_SHIFT);
    }
}

static void dumpBlock(const char* label, const uint8_t* block) {
    (void)fprintf(stderr, "  %s block:", label);
    for (int i = 0; i < BPTC_BLOCK_BYTES; i++) {
        (void)fprintf(stderr, " %02x", block[i]);
    }
    (void)fprintf(stderr, "\n");
}

// Goal: our hand-typed tables equal Mesa's. Method: memcmp the plain arrays, field-compare the
// mode structs (Mesa's use int/bool, ours uint8). Anchors are Mesa's anchor_indices[0..2].
static void testTables(void) {
    CHECK(memcmp(bptcPartitions2, partition_table1, sizeof(bptcPartitions2)) == 0);
    CHECK(memcmp(bptcPartitions3, partition_table2, sizeof(bptcPartitions3)) == 0);
    CHECK(memcmp(bptcAnchors2, anchor_indices[0], sizeof(bptcAnchors2)) == 0);
    CHECK(memcmp(bptcAnchors3a, anchor_indices[1], sizeof(bptcAnchors3a)) == 0);
    CHECK(memcmp(bptcAnchors3b, anchor_indices[2], sizeof(bptcAnchors3b)) == 0);

    CHECK(ARRAY_COUNT_BC7 == sizeof(bptc_unorm_modes) / sizeof(bptc_unorm_modes[0]));
    for (int modeIndex = 0; modeIndex < ARRAY_COUNT_BC7; modeIndex++) {
        const BC7Mode* ours = &bc7Modes[modeIndex];
        const struct bptc_unorm_mode* mesa = &bptc_unorm_modes[modeIndex];
        CHECK(ours->subsets == mesa->n_subsets);
        CHECK(ours->partitionBits == mesa->n_partition_bits);
        CHECK(ours->rotationBits == (mesa->has_rotation_bits ? 2 : 0));
        CHECK(ours->selectorBits == (mesa->has_index_selection_bit ? 1 : 0));
        CHECK(ours->colorBits == mesa->n_color_bits);
        CHECK(ours->alphaBits == mesa->n_alpha_bits);
        CHECK(ours->endpointPBits == mesa->has_endpoint_pbits);
        CHECK(ours->sharedPBits == mesa->has_shared_pbits);
        CHECK(ours->indexBits == mesa->n_index_bits);
        CHECK(ours->alphaIndexBits == mesa->n_secondary_index_bits);
    }

    CHECK(ARRAY_COUNT_BC6H == sizeof(bptc_float_modes) / sizeof(bptc_float_modes[0]));
    for (int modeIndex = 0; modeIndex < ARRAY_COUNT_BC6H; modeIndex++) {
        const BC6HMode* ours = &bc6hModes[modeIndex];
        const struct bptc_float_mode* mesa = &bptc_float_modes[modeIndex];
        CHECK(ours->reserved == mesa->reserved);
        if (mesa->reserved) {
            continue;
        }
        CHECK(ours->transformed == mesa->transformed_endpoints);
        CHECK(ours->partitionBits == mesa->n_partition_bits);
        CHECK(ours->endpointBits == mesa->n_endpoint_bits);
        CHECK(ours->indexBits == mesa->n_index_bits);
        for (int channel = 0; channel < 3; channel++) {
            CHECK(ours->deltaBits[channel] == mesa->n_delta_bits[channel]);
        }
        for (int fieldIndex = 0; fieldIndex < BC6H_FIELDS_MAX; fieldIndex++) {
            const BC6HField* field = &ours->fields[fieldIndex];
            const struct bptc_float_bitfield* mesaField = &mesa->bitfields[fieldIndex];
            CHECK(field->endpoint == mesaField->endpoint);
            if (mesaField->endpoint == -1) {
                break;
            }
            CHECK(field->channel == mesaField->component);
            CHECK(field->shift == mesaField->offset);
            CHECK(field->bits == mesaField->n_bits);
            CHECK(field->reverse == mesaField->reverse);
        }
    }
}

// Goal: every BC7 mode, plus reserved mode 8, decodes bit-exactly. Method: random payloads with
// the mode's unary prefix forced into byte 0, compared against Mesa's block decoder.
static void testBC7Blocks(void) {
    for (uint32_t mode = 0; mode <= BC7_MODE_RESERVED; mode++) {
        bool reported = false;
        for (int sample = 0; sample < BLOCKS_PER_MODE; sample++) {
            uint8_t block[BPTC_BLOCK_BYTES];
            randomBytes(block, sizeof(block));
            if (mode == BC7_MODE_RESERVED) {
                block[0] = 0;
            } else {
                block[0] = (uint8_t)((block[0] & ~((2U << mode) - 1)) | (1U << mode));
            }

            uint8_t ours[BPTC_TEXELS * 4];
            uint8_t mesa[BPTC_TEXELS * 4];
            memset(ours, 0xcd, sizeof(ours));
            BPTCDecoder_decodeBC7Block(block, ours, BC7_ROW_BYTES);
            mesaDecodeBC7Block(4, 4, block, mesa, BC7_ROW_BYTES);
            const bool same = memcmp(ours, mesa, sizeof(ours)) == 0;
            if (!same && !reported) {
                dumpBlock("BC7", block);
            }
            CHECK_ONCE(same, reported);
        }
    }
}

// the four reserved 5-bit prefixes; a 2-bit mode (bit 1 clear) is never reserved
static const uint32_t bc6hReservedPrefixes[] = {0x13, 0x17, 0x1b, 0x1f};

static bool isReservedBC6H(const uint8_t* block) {
    if ((block[0] & 2U) == 0) {
        return false;
    }
    const uint32_t modeBits = block[0] & BC6H_MODE_PREFIX_MASK;
    for (size_t i = 0; i < sizeof(bc6hReservedPrefixes) / sizeof(bc6hReservedPrefixes[0]); i++) {
        if (modeBits == bc6hReservedPrefixes[i]) {
            return true;
        }
    }
    return false;
}

// reserved modes are black with alpha 1.0; Mesa writes alpha 0x0001 (1.0f into a uint16), and
// checking that too means a Mesa fix shows up here
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): swapped, both alpha checks fail
static bool isReservedBlack(const uint16_t* ours, const uint16_t* mesa) {
    for (size_t texel = 0; texel < BPTC_TEXELS; texel++) {
        const uint16_t* our = &ours[texel * 4];
        if (our[0] != 0 || our[1] != 0 || our[2] != 0 || our[3] != BPTC_FP16_ONE) {
            return false;
        }
        if (mesa[(texel * 4) + 3] != 0x0001) {
            return false;
        }
    }
    return true;
}

// Goal: all 18 BC6H mode patterns, signed and unsigned, decode bit-exactly; reserved modes give
// black with alpha 1.0. Method: random payloads with each 5-bit prefix (2-bit modes reached via
// prefixes with bit 1 clear), compared against Mesa. Mesa writes reserved alpha as 0x0001
// (1.0f into a uint16), so there only RGB is compared and alpha is pinned to 0x3c00.
static void testBC6HBlocks(void) {
    for (int signedness = 0; signedness < 2; signedness++) {
        const bool isSigned = signedness == 1;
        for (uint32_t prefix = 0; prefix < BC6H_MODE_PREFIXES; prefix++) {
            bool reported = false;
            for (int sample = 0; sample < BC6H_BLOCKS_PER_PREFIX; sample++) {
                uint8_t block[BPTC_BLOCK_BYTES];
                randomBytes(block, sizeof(block));
                block[0] = (uint8_t)((block[0] & ~BC6H_MODE_PREFIX_MASK) | prefix);

                uint16_t ours[BPTC_TEXELS * 4];
                uint16_t mesa[BPTC_TEXELS * 4];
                memset(ours, 0xcd, sizeof(ours));
                BPTCDecoder_decodeBC6HBlock(block, (uint8_t*)ours, BC6H_ROW_BYTES, isSigned);
                mesaDecodeBC6HBlock(4, 4, block, mesa, BC6H_ROW_BYTES, isSigned);

                bool same = false;
                if (isReservedBC6H(block)) {
                    same = isReservedBlack(ours, mesa);
                } else {
                    same = memcmp(ours, mesa, sizeof(ours)) == 0;
                }
                if (!same && !reported) {
                    dumpBlock(isSigned ? "BC6H SF" : "BC6H UF", block);
                }
                CHECK_ONCE(same, reported);
            }
        }
    }
}

typedef struct ImageSize {
    int width;
    int height;
} ImageSize;

// 1x1 and 2x2 are all clip; 13x7 clips both edges; 130x130 and 130x257 have odd block counts
// with partial edges; 64x256 is exactly block-aligned
static const ImageSize imageSizes[] = {
    {1, 1}, {2, 2}, {4, 4}, {13, 7}, {130, 130}, {130, 257}, {64, 256},
};
#define IMAGE_SIZE_COUNT ((int)(sizeof(imageSizes) / sizeof(imageSizes[0])))

static size_t blockCount(int width, int height) {
    return (size_t)((width + 3) / 4) * (size_t)((height + 3) / 4);
}

// Goal: BPTCImage_decode* places and clips BPTC blocks right. Method: whole random images vs
// Mesa's image decoders; exact-size buffers so ASan catches any overrun.
static void testImages(void) {
    for (int sizeIndex = 0; sizeIndex < IMAGE_SIZE_COUNT; sizeIndex++) {
        const int width = imageSizes[sizeIndex].width;
        const int height = imageSizes[sizeIndex].height;
        const size_t sourceSize = blockCount(width, height) * BPTC_BLOCK_BYTES;
        const int sourceRowStride = (width + 3) / 4 * BPTC_BLOCK_BYTES;
        uint8_t* source = malloc(sourceSize);
        assert(source != NULL);
        randomBytes(source, sourceSize);

        const size_t size7 = (size_t)width * (size_t)height * BPTC_IMAGE_BC7_TEXEL_BYTES;
        uint8_t* ours7 = malloc(size7);
        uint8_t* mesa7 = malloc(size7);
        assert(ours7 != NULL && mesa7 != NULL);
        memset(ours7, 0xcd, size7);
        BPTCImage_decodeBC7(source, ours7, width, height);
        mesaDecodeBC7Image(width, height, source, sourceRowStride, mesa7, width * 4);
        CHECK(memcmp(ours7, mesa7, size7) == 0);
        free(ours7);
        free(mesa7);

        const size_t size6 = (size_t)width * (size_t)height * BPTC_IMAGE_BC6H_TEXEL_BYTES;
        for (int signedness = 0; signedness < 2; signedness++) {
            const bool isSigned = signedness == 1;
            uint16_t* ours6 = malloc(size6);
            uint16_t* mesa6 = malloc(size6);
            assert(ours6 != NULL && mesa6 != NULL);
            memset(ours6, 0xcd, size6);
            BPTCImage_decodeBC6H(source, (uint8_t*)ours6, width, height, isSigned);
            mesaDecodeBC6HImage(width, height, source, sourceRowStride, mesa6,
                                width * BPTC_IMAGE_BC6H_TEXEL_BYTES, isSigned);
            // the reserved-mode alpha bug again: every correct alpha is 1.0
            for (size_t texel = 0; texel < (size_t)width * (size_t)height; texel++) {
                mesa6[(texel * 4) + 3] = BPTC_FP16_ONE;
            }
            CHECK(memcmp(ours6, mesa6, size6) == 0);
            free(ours6);
            free(mesa6);
        }
        free(source);
    }
}

// Goal: the sizes the image path relies on. Method: the spec's block and texel sizes.
static void testSizes(void) {
    CHECK(BPTC_BLOCK_BYTES == 16);  // both formats: 16-byte blocks
    CHECK(BPTC_IMAGE_BC7_TEXEL_BYTES == 4);
    CHECK(BPTC_IMAGE_BC6H_TEXEL_BYTES == HALF_TEXEL_BYTES);
}

int main(void) {
    testTables();
    testSizes();
    testBC7Blocks();
    testBC6HBlocks();
    testImages();
    if (failures > 0) {
        (void)fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    (void)printf("all checks passed\n");
    return 0;
}
