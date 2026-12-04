// BC6H and BC7 (BPTC) block decoders, written for a texture decoder on a PowerVR GPU with no
// BPTC path (the host had to decompress these formats on the guest CPU instead). Whole-block
// decode: BC7 is specialized per mode and goes through a per-block palette, all 16 indices come
// out of one 64-bit field with the anchor bits re-inserted. Tables are the spec's, same values
// as Mesa's texcompress_bptc_tmp.h, which tests/test_bptc_decoder.c uses as the oracle.

#ifndef BPTC_DECODER_H
#define BPTC_DECODER_H

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

_Static_assert(__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__, "BPTC_reader loads blocks as LE words");

#define BPTC_BLOCK_BYTES 16
#define BPTC_BLOCK_BITS 128
#define BPTC_TEXELS 16
#define BPTC_PARTITIONS 64
#define BPTC_FP16_ONE 0x3c00
#define BPTC_WORD_BYTES 8
#define BPTC_WORD_BITS 64U
#define BPTC_CHANNEL_BITS 8U  // BC7 decodes to 8 bits per channel

static inline unsigned __int128 BPTC_load(const uint8_t* block) {
    uint64_t low;
    uint64_t high;
    memcpy(&low, block, BPTC_WORD_BYTES);
    memcpy(&high, block + BPTC_WORD_BYTES, BPTC_WORD_BYTES);
    return ((unsigned __int128)high << BPTC_WORD_BITS) | low;
}

// bits [offset, offset + count): random access, so BC7's per-mode decode folds every read
static inline uint32_t BPTC_bits(unsigned __int128 bits, uint32_t offset, uint32_t count) {
    assert(count <= 16 && offset + count <= BPTC_BLOCK_BITS);
    return (uint32_t)(bits >> offset) & ((1U << count) - 1);
}

// an index field: at most 16 x 4 - 1 = 63 bits
static inline uint64_t BPTC_bits64(unsigned __int128 bits, uint32_t offset, uint32_t count) {
    assert(count < 64 && offset + count <= BPTC_BLOCK_BITS);
    return (uint64_t)(bits >> offset) & ((1ULL << count) - 1);
}

// BC6H's endpoint fields are a table walk, so it keeps a sequential reader
typedef struct BPTCReader {
    unsigned __int128 bits;
    uint32_t consumed;
} BPTCReader;

static inline BPTCReader BPTC_reader(const uint8_t* block) {
    BPTCReader reader = {BPTC_load(block), 0};
    return reader;
}

static inline uint32_t BPTC_take(BPTCReader* reader, uint32_t count) {
    assert(count <= 16);
    assert(reader->consumed + count <= BPTC_BLOCK_BITS);
    uint32_t value = (uint32_t)reader->bits & ((1U << count) - 1);
    reader->bits >>= count;
    reader->consumed += count;
    return value;
}

// 2 bits per texel: which subset texel i belongs to
static const uint32_t bptcPartitions2[BPTC_PARTITIONS] = {
    0x50505050, 0x40404040, 0x54545454, 0x54505040, 0x50404000, 0x55545450, 0x55545040, 0x54504000,
    0x50400000, 0x55555450, 0x55544000, 0x54400000, 0x55555440, 0x55550000, 0x55555500, 0x55000000,
    0x55150100, 0x00004054, 0x15010000, 0x00405054, 0x00004050, 0x15050100, 0x05010000, 0x40505054,
    0x00404050, 0x05010100, 0x14141414, 0x05141450, 0x01155440, 0x00555500, 0x15014054, 0x05414150,
    0x44444444, 0x55005500, 0x11441144, 0x05055050, 0x05500550, 0x11114444, 0x41144114, 0x44111144,
    0x15055054, 0x01055040, 0x05041050, 0x05455150, 0x14414114, 0x50050550, 0x41411414, 0x00141400,
    0x00041504, 0x00105410, 0x10541000, 0x04150400, 0x50410514, 0x41051450, 0x05415014, 0x14054150,
    0x41050514, 0x41505014, 0x40011554, 0x54150140, 0x50505500, 0x00555050, 0x15151010, 0x54540404,
};

static const uint32_t bptcPartitions3[BPTC_PARTITIONS] = {
    0xaa685050, 0x6a5a5040, 0x5a5a4200, 0x5450a0a8, 0xa5a50000, 0xa0a05050, 0x5555a0a0, 0x5a5a5050,
    0xaa550000, 0xaa555500, 0xaaaa5500, 0x90909090, 0x94949494, 0xa4a4a4a4, 0xa9a59450, 0x2a0a4250,
    0xa5945040, 0x0a425054, 0xa5a5a500, 0x55a0a0a0, 0xa8a85454, 0x6a6a4040, 0xa4a45000, 0x1a1a0500,
    0x0050a4a4, 0xaaa59090, 0x14696914, 0x69691400, 0xa08585a0, 0xaa821414, 0x50a4a450, 0x6a5a0200,
    0xa9a58000, 0x5090a0a8, 0xa8a09050, 0x24242424, 0x00aa5500, 0x24924924, 0x24499224, 0x50a50a50,
    0x500aa550, 0xaaaa4444, 0x66660000, 0xa5a0a5a0, 0x50a050a0, 0x69286928, 0x44aaaa44, 0x66666600,
    0xaa444444, 0x54a854a8, 0x95809580, 0x96969600, 0xa85454a8, 0x80959580, 0xaa141414, 0x96960000,
    0xaaaa1414, 0xa05050a0, 0xa0a5a5a0, 0x96000000, 0x40804080, 0xa9a8a9a8, 0xaaaaaa44, 0x2a4a5254,
};

// anchor texel of subset 1 (two subsets), and of subsets 1 and 2 (three subsets)
static const uint8_t bptcAnchors2[BPTC_PARTITIONS] = {
    15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15,
    15,  2,  8,  2,  2,  8,  8, 15,  2,  8,  2,  2,  8,  8,  2,  2,
    15, 15,  6,  8,  2,  8, 15, 15,  2,  8,  2,  2,  2, 15, 15,  6,
     6,  2,  6,  8, 15, 15,  2,  2, 15, 15, 15, 15, 15,  2,  2, 15,
};

static const uint8_t bptcAnchors3a[BPTC_PARTITIONS] = {
     3,  3, 15, 15,  8,  3, 15, 15,  8,  8,  6,  6,  6,  5,  3,  3,
     3,  3,  8, 15,  3,  3,  6, 10,  5,  8,  8,  6,  8,  5, 15, 15,
     8, 15,  3,  5,  6, 10,  8, 15, 15,  3, 15,  5, 15, 15, 15, 15,
     3, 15,  5,  5,  5,  8,  5, 10,  5, 10,  8, 13, 15, 12,  3,  3,
};

static const uint8_t bptcAnchors3b[BPTC_PARTITIONS] = {
    15,  8,  8,  3, 15, 15,  3,  8, 15, 15, 15, 15, 15, 15, 15,  8,
    15,  8, 15,  3, 15,  8, 15,  8,  3, 15,  6, 10, 15, 15, 10,  8,
    15,  3, 15, 10, 10,  8,  9, 10,  6, 15,  8, 15,  3,  6,  6,  8,
    15,  3, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15,  3, 15, 15,  8,
};

static const uint8_t bptcWeights2[4] = {0, 21, 43, 64};
static const uint8_t bptcWeights3[8] = {0, 9, 18, 27, 37, 46, 55, 64};
static const uint8_t bptcWeights4[16] = {0,  4,  9,  13, 17, 21, 26, 30,
                                         34, 38, 43, 47, 51, 55, 60, 64,};

static inline const uint8_t* BPTC_weights(uint32_t indexBits) {
    assert(indexBits >= 2 && indexBits <= 4);
    if (indexBits == 2) {
        return bptcWeights2;
    }
    if (indexBits == 3) {
        return bptcWeights3;
    }
    return bptcWeights4;
}

// weights are 64ths: (64 - w) * endpoint0 + w * endpoint1, rounded
#define BPTC_WEIGHT_ONE 64
#define BPTC_WEIGHT_ROUND 32
#define BPTC_WEIGHT_SHIFT 6

static inline int32_t BPTC_interpolate(int32_t endpoint0, int32_t endpoint1, uint32_t weight) {
    assert(weight <= BPTC_WEIGHT_ONE);
    const int32_t sum =
        ((BPTC_WEIGHT_ONE - (int32_t)weight) * endpoint0) + ((int32_t)weight * endpoint1);
    // BC6H signed endpoints go negative; the spec means an arithmetic shift, as clang and gcc give
    return (sum + BPTC_WEIGHT_ROUND) >> BPTC_WEIGHT_SHIFT;  // NOLINT(bugprone-signed-bitwise)
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): a swap fails every Mesa oracle check
static inline uint64_t BPTC_insertZero(uint64_t value, uint32_t position) {
    assert(position < BPTC_WORD_BITS);
    assert((value >> (BPTC_WORD_BITS - 1)) == 0);  // the top bit is shifted out
    const uint64_t low = (1ULL << position) - 1;
    return (value & low) | ((value & ~low) << 1U);
}

// anchor texels store their index one bit short (implicit 0 MSB); put the 0 back, lowest anchor
// first, so texel t's index sits at bit t * indexBits and all 16 extract independently
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): a swap fails every Mesa oracle check
static inline uint64_t BPTC_expandIndices(uint64_t stored, uint32_t indexBits, uint32_t subsets,
                                          uint32_t partition) {
    assert(partition < BPTC_PARTITIONS);
    assert(indexBits >= 2 && indexBits <= 4);
    uint64_t indices = BPTC_insertZero(stored, indexBits - 1);
    if (subsets == 2) {
        return BPTC_insertZero(indices, ((bptcAnchors2[partition] + 1U) * indexBits) - 1);
    }
    if (subsets == 3) {
        uint32_t low = bptcAnchors3a[partition];
        uint32_t high = bptcAnchors3b[partition];
        assert(low != high);
        if (low > high) {
            low = bptcAnchors3b[partition];
            high = bptcAnchors3a[partition];
        }
        indices = BPTC_insertZero(indices, ((low + 1) * indexBits) - 1);
        return BPTC_insertZero(indices, ((high + 1) * indexBits) - 1);
    }
    return indices;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): a swap fails every Mesa oracle check
static inline uint32_t BPTC_subsetMap(uint32_t subsets, uint32_t partition) {
    if (subsets == 2) {
        return bptcPartitions2[partition];
    }
    if (subsets == 3) {
        return bptcPartitions3[partition];
    }
    return 0;
}

// -- BC7

typedef struct BC7Mode {
    uint8_t subsets;
    uint8_t partitionBits;
    uint8_t rotationBits;
    uint8_t selectorBits;
    uint8_t colorBits;
    uint8_t alphaBits;
    uint8_t endpointPBits;
    uint8_t sharedPBits;
    uint8_t indexBits;
    uint8_t alphaIndexBits;
} BC7Mode;

static const BC7Mode bc7Modes[8] = {
    {3, 4, 0, 0, 4, 0, 1, 0, 3, 0},
    {2, 6, 0, 0, 6, 0, 0, 1, 3, 0},
    {3, 6, 0, 0, 5, 0, 0, 0, 2, 0},
    {2, 6, 0, 0, 7, 0, 1, 0, 2, 0},
    {1, 0, 2, 1, 5, 6, 0, 0, 2, 3},
    {1, 0, 2, 0, 7, 8, 0, 0, 2, 2},
    {1, 0, 0, 0, 7, 7, 1, 0, 4, 0},
    {2, 6, 0, 0, 5, 5, 1, 0, 2, 0},
};

// n-bit endpoint to 8 bits by replicating its top bits; n >= 5 for every mode
static inline uint8_t BC7_expand(uint32_t value, uint32_t bits) {
    assert(bits >= 5 && bits <= BPTC_CHANNEL_BITS);
    const uint32_t high = value << (BPTC_CHANNEL_BITS - bits);
    return (uint8_t)(high | (value >> ((2 * bits) - BPTC_CHANNEL_BITS)));
}

// endpoints[subset * 2 + end][channel], expanded to 8 bits; returns the offset past the p-bits
#define BC7_ENDPOINTS_MAX 6     // 3 subsets x 2 ends, mode 0 and 2
#define BC7_ALPHA_OPAQUE 255

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): a swap fails every Mesa oracle check
static inline uint32_t BC7_readEndpoints(const BC7Mode* mode, unsigned __int128 bits,
                                         uint32_t offset, uint8_t endpoints[BC7_ENDPOINTS_MAX][4]) {
    const uint32_t count = mode->subsets * 2U;
    const uint32_t alphaOffset = offset + (3 * count * mode->colorBits);
    const uint32_t pbitOffset = alphaOffset + (count * mode->alphaBits);
    const uint32_t pbitCount = mode->endpointPBits | mode->sharedPBits;
    for (uint32_t end = 0; end < count; end++) {
        // p-bits append one LSB to every channel the mode stores (alpha only if stored)
        uint32_t pbit = 0;
        if (mode->endpointPBits != 0) {
            pbit = BPTC_bits(bits, pbitOffset + end, 1);
        } else if (mode->sharedPBits != 0) {
            pbit = BPTC_bits(bits, pbitOffset + (end / 2), 1);
        }

        for (uint32_t channel = 0; channel < 3; channel++) {
            const uint32_t rawOffset = offset + (((channel * count) + end) * mode->colorBits);
            const uint32_t raw = BPTC_bits(bits, rawOffset, mode->colorBits);
            endpoints[end][channel] =
                BC7_expand((raw << pbitCount) | pbit, mode->colorBits + pbitCount);
        }
        endpoints[end][3] = BC7_ALPHA_OPAQUE;
        if (mode->alphaBits != 0) {
            const uint32_t rawOffset = alphaOffset + (end * mode->alphaBits);
            const uint32_t raw = BPTC_bits(bits, rawOffset, mode->alphaBits);
            endpoints[end][3] = BC7_expand((raw << pbitCount) | pbit, mode->alphaBits + pbitCount);
        }
    }
    if (mode->endpointPBits != 0) {
        return pbitOffset + count;
    }
    return pbitOffset + (mode->sharedPBits != 0 ? mode->subsets : 0);
}

#define BC7_PALETTE_MAX 24        // 3 subsets x 8 weights, mode 0
#define BC7_SECOND_PALETTE_MAX 8  // 3-bit alpha indices, mode 4
#define BC7_MODE_RESERVED 8       // no mode bit in the first byte

// palette[subset << indexBits | index] = the RGBA8 texel that index decodes to, packed LE
static inline void BC7_buildPalette(const uint8_t endpoints[BC7_ENDPOINTS_MAX][4], uint32_t subsets,
                                    uint32_t indexBits, uint32_t* palette) {
    assert((subsets << indexBits) <= BC7_PALETTE_MAX);
    const uint8_t* weights = BPTC_weights(indexBits);
    for (uint32_t subset = 0; subset < subsets; subset++) {
        const uint8_t* endpoint0 = endpoints[(size_t)subset * 2];
        const uint8_t* endpoint1 = endpoints[((size_t)subset * 2) + 1];
        for (uint32_t index = 0; index < (1U << indexBits); index++) {
            uint32_t packed = 0;
            for (uint32_t channel = 0; channel < 4; channel++) {
                const int32_t value =
                    BPTC_interpolate(endpoint0[channel], endpoint1[channel], weights[index]);
                packed |= (uint32_t)value << (BPTC_CHANNEL_BITS * channel);
            }
            palette[(subset << indexBits) | index] = packed;
        }
    }
}

// texel t of a 4x4 block whose rows are rowStride bytes apart
static inline void BC7_store(uint8_t* texels, size_t rowStride, uint32_t texel, uint32_t packed) {
    assert(texel < BPTC_TEXELS);
    memcpy(texels + ((size_t)(texel >> 2U) * rowStride) + ((size_t)(texel & 3U) * 4), &packed, 4);
}

// one mode's decode, inlined per literal mode so every field width and offset is a constant
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): a swap fails every Mesa oracle check
static inline __attribute__((always_inline)) void BC7_decodeMode(unsigned __int128 bits,
                                                                 uint32_t modeIndex,
                                                                 uint8_t* texels,
                                                                 size_t rowStride) {
    const BC7Mode* mode = &bc7Modes[modeIndex];
    uint32_t offset = modeIndex + 1;
    const uint32_t partition = BPTC_bits(bits, offset, mode->partitionBits);
    offset += mode->partitionBits;
    const uint32_t rotation = BPTC_bits(bits, offset, mode->rotationBits);
    offset += mode->rotationBits;
    const uint32_t selector = BPTC_bits(bits, offset, mode->selectorBits);
    offset += mode->selectorBits;

    uint8_t endpoints[BC7_ENDPOINTS_MAX][4];
    offset = BC7_readEndpoints(mode, bits, offset, endpoints);

    const uint32_t indexCount = (BPTC_TEXELS * mode->indexBits) - mode->subsets;
    const uint64_t indices = BPTC_expandIndices(BPTC_bits64(bits, offset, indexCount),
                                                mode->indexBits, mode->subsets, partition);
    offset += indexCount;
    const uint32_t indexMask = (1U << mode->indexBits) - 1;
    uint32_t palette[BC7_PALETTE_MAX];

    if (mode->alphaIndexBits == 0) {
        assert(offset == BPTC_BLOCK_BITS);
        const uint32_t subsetMap = BPTC_subsetMap(mode->subsets, partition);
        BC7_buildPalette(endpoints, mode->subsets, mode->indexBits, palette);
        for (uint32_t texel = 0; texel < BPTC_TEXELS; texel++) {
            const uint32_t subset = (subsetMap >> (texel * 2)) & 3U;
            assert(subset < mode->subsets);
            const uint32_t index = (uint32_t)(indices >> (texel * mode->indexBits)) & indexMask;
            BC7_store(texels, rowStride, texel, palette[(subset << mode->indexBits) | index]);
        }
        return;
    }

    // modes 4/5: one subset and a second index set; mode 4's selector picks which set is colour
    const uint32_t secondCount = (BPTC_TEXELS * mode->alphaIndexBits) - 1;
    const uint64_t secondIndices = BPTC_expandIndices(BPTC_bits64(bits, offset, secondCount),
                                                      mode->alphaIndexBits, 1, 0);
    assert(offset + secondCount == BPTC_BLOCK_BITS);
    const uint32_t secondMask = (1U << mode->alphaIndexBits) - 1;

    // rotation 1/2/3 swaps alpha with R/G/B after interpolation; interpolation is per channel,
    // so swapping the endpoints first gives the same texels with no per-texel swap
    uint32_t alphaChannel = 3;
    if (rotation != 0) {
        alphaChannel = rotation - 1;
        for (uint32_t end = 0; end < 2; end++) {
            const uint8_t swap = endpoints[end][3];
            endpoints[end][3] = endpoints[end][alphaChannel];
            endpoints[end][alphaChannel] = swap;
        }
    }

    uint32_t secondPalette[BC7_SECOND_PALETTE_MAX];
    BC7_buildPalette(endpoints, 1, mode->indexBits, palette);
    BC7_buildPalette(endpoints, 1, mode->alphaIndexBits, secondPalette);
    const uint32_t alphaMask = 0xffU << (BPTC_CHANNEL_BITS * alphaChannel);
    // which channels come from the second set: alpha normally, colour when the selector is set
    const uint32_t secondChannels = selector != 0 ? ~alphaMask : alphaMask;
    for (uint32_t texel = 0; texel < BPTC_TEXELS; texel++) {
        const uint32_t firstIndex = (uint32_t)(indices >> (texel * mode->indexBits)) & indexMask;
        const uint32_t first = palette[firstIndex];
        const uint32_t second =
            secondPalette[(uint32_t)(secondIndices >> (texel * mode->alphaIndexBits)) & secondMask];
        const uint32_t packed = (first & ~secondChannels) | (second & secondChannels);
        BC7_store(texels, rowStride, texel, packed);
    }
}

// texels: 4x4 RGBA8, rows rowStride bytes apart (16 = packed), so interior blocks of an image
// decode in place with no staging copy
static inline void BPTCDecoder_decodeBC7Block(const uint8_t* block, uint8_t* texels,
                                              size_t rowStride) {
    assert(rowStride >= 16);
    const unsigned __int128 bits = BPTC_load(block);
    // the case labels are the BC7 mode numbers; each passes its literal so the decode specializes
    // NOLINTBEGIN(readability-magic-numbers)
    switch (block[0] == 0 ? BC7_MODE_RESERVED : __builtin_ctz(block[0])) {
        case 0: BC7_decodeMode(bits, 0, texels, rowStride); return;
        case 1: BC7_decodeMode(bits, 1, texels, rowStride); return;
        case 2: BC7_decodeMode(bits, 2, texels, rowStride); return;
        case 3: BC7_decodeMode(bits, 3, texels, rowStride); return;
        case 4: BC7_decodeMode(bits, 4, texels, rowStride); return;
        case 5: BC7_decodeMode(bits, 5, texels, rowStride); return;
        case 6: BC7_decodeMode(bits, 6, texels, rowStride); return;
        case 7: BC7_decodeMode(bits, 7, texels, rowStride); return;
        default:
            // mode 8 (no mode bit in the first byte) is reserved: the spec decodes it to all zeros
            for (uint32_t row = 0; row < 4; row++) {
                memset(texels + ((size_t)row * rowStride), 0, 16);
            }
            return;
    }
    // NOLINTEND(readability-magic-numbers)
}

// -- BC6H

typedef struct BC6HField {
    int8_t endpoint;  // -1 ends the list
    uint8_t channel;
    uint8_t shift;
    uint8_t bits;
    bool reverse;
} BC6HField;

#define BC6H_FIELDS_MAX 24  // longest field list, mode 00

typedef struct BC6HMode {
    bool reserved;
    bool transformed;
    uint8_t partitionBits;
    uint8_t endpointBits;
    uint8_t indexBits;
    uint8_t deltaBits[3];
    BC6HField fields[BC6H_FIELDS_MAX];
} BC6HMode;

// index = 2-bit mode 0/1, or 2 + ((m5 >> 1) & 0xe | (m5 & 1)) for the 5-bit modes
static const BC6HMode bc6hModes[18] = {
    /* 00 */
    {false, true, 5, 10, 3, {5, 5, 5},
     {{2, 1, 4, 1, false}, {2, 2, 4, 1, false}, {3, 2, 4, 1, false}, {0, 0, 0, 10, false},
      {0, 1, 0, 10, false}, {0, 2, 0, 10, false}, {1, 0, 0, 5, false}, {3, 1, 4, 1, false},
      {2, 1, 0, 4, false}, {1, 1, 0, 5, false}, {3, 2, 0, 1, false}, {3, 1, 0, 4, false},
      {1, 2, 0, 5, false}, {3, 2, 1, 1, false}, {2, 2, 0, 4, false}, {2, 0, 0, 5, false},
      {3, 2, 2, 1, false}, {3, 0, 0, 5, false}, {3, 2, 3, 1, false}, {.endpoint = -1},},},
    /* 01 */
    {false, true, 5, 7, 3, {6, 6, 6},
     {{2, 1, 5, 1, false}, {3, 1, 4, 1, false}, {3, 1, 5, 1, false}, {0, 0, 0, 7, false},
      {3, 2, 0, 1, false}, {3, 2, 1, 1, false}, {2, 2, 4, 1, false}, {0, 1, 0, 7, false},
      {2, 2, 5, 1, false}, {3, 2, 2, 1, false}, {2, 1, 4, 1, false}, {0, 2, 0, 7, false},
      {3, 2, 3, 1, false}, {3, 2, 5, 1, false}, {3, 2, 4, 1, false}, {1, 0, 0, 6, false},
      {2, 1, 0, 4, false}, {1, 1, 0, 6, false}, {3, 1, 0, 4, false}, {1, 2, 0, 6, false},
      {2, 2, 0, 4, false}, {2, 0, 0, 6, false}, {3, 0, 0, 6, false}, {.endpoint = -1},},},
    /* 00010 */
    {false, true, 5, 11, 3, {5, 4, 4},
     {{0, 0, 0, 10, false}, {0, 1, 0, 10, false}, {0, 2, 0, 10, false}, {1, 0, 0, 5, false},
      {0, 0, 10, 1, false}, {2, 1, 0, 4, false}, {1, 1, 0, 4, false}, {0, 1, 10, 1, false},
      {3, 2, 0, 1, false}, {3, 1, 0, 4, false}, {1, 2, 0, 4, false}, {0, 2, 10, 1, false},
      {3, 2, 1, 1, false}, {2, 2, 0, 4, false}, {2, 0, 0, 5, false}, {3, 2, 2, 1, false},
      {3, 0, 0, 5, false}, {3, 2, 3, 1, false}, {.endpoint = -1},},},
    /* 00011 */
    {false, false, 0, 10, 4, {10, 10, 10},
     {{0, 0, 0, 10, false}, {0, 1, 0, 10, false}, {0, 2, 0, 10, false}, {1, 0, 0, 10, false},
      {1, 1, 0, 10, false}, {1, 2, 0, 10, false}, {.endpoint = -1},},},
    /* 00110 */
    {false, true, 5, 11, 3, {4, 5, 4},
     {{0, 0, 0, 10, false}, {0, 1, 0, 10, false}, {0, 2, 0, 10, false}, {1, 0, 0, 4, false},
      {0, 0, 10, 1, false}, {3, 1, 4, 1, false}, {2, 1, 0, 4, false}, {1, 1, 0, 5, false},
      {0, 1, 10, 1, false}, {3, 1, 0, 4, false}, {1, 2, 0, 4, false}, {0, 2, 10, 1, false},
      {3, 2, 1, 1, false}, {2, 2, 0, 4, false}, {2, 0, 0, 4, false}, {3, 2, 0, 1, false},
      {3, 2, 2, 1, false}, {3, 0, 0, 4, false}, {2, 1, 4, 1, false}, {3, 2, 3, 1, false},
      {.endpoint = -1},},},
    /* 00111 */
    {false, true, 0, 11, 4, {9, 9, 9},
     {{0, 0, 0, 10, false}, {0, 1, 0, 10, false}, {0, 2, 0, 10, false}, {1, 0, 0, 9, false},
      {0, 0, 10, 1, false}, {1, 1, 0, 9, false}, {0, 1, 10, 1, false}, {1, 2, 0, 9, false},
      {0, 2, 10, 1, false}, {.endpoint = -1},},},
    /* 01010 */
    {false, true, 5, 11, 3, {4, 4, 5},
     {{0, 0, 0, 10, false}, {0, 1, 0, 10, false}, {0, 2, 0, 10, false}, {1, 0, 0, 4, false},
      {0, 0, 10, 1, false}, {2, 2, 4, 1, false}, {2, 1, 0, 4, false}, {1, 1, 0, 4, false},
      {0, 1, 10, 1, false}, {3, 2, 0, 1, false}, {3, 1, 0, 4, false}, {1, 2, 0, 5, false},
      {0, 2, 10, 1, false}, {2, 2, 0, 4, false}, {2, 0, 0, 4, false}, {3, 2, 1, 1, false},
      {3, 2, 2, 1, false}, {3, 0, 0, 4, false}, {3, 2, 4, 1, false}, {3, 2, 3, 1, false},
      {.endpoint = -1},},},
    /* 01011 */
    {false, true, 0, 12, 4, {8, 8, 8},
     {{0, 0, 0, 10, false}, {0, 1, 0, 10, false}, {0, 2, 0, 10, false}, {1, 0, 0, 8, false},
      {0, 0, 10, 2, true}, {1, 1, 0, 8, false}, {0, 1, 10, 2, true}, {1, 2, 0, 8, false},
      {0, 2, 10, 2, true}, {.endpoint = -1},},},
    /* 01110 */
    {false, true, 5, 9, 3, {5, 5, 5},
     {{0, 0, 0, 9, false}, {2, 2, 4, 1, false}, {0, 1, 0, 9, false}, {2, 1, 4, 1, false},
      {0, 2, 0, 9, false}, {3, 2, 4, 1, false}, {1, 0, 0, 5, false}, {3, 1, 4, 1, false},
      {2, 1, 0, 4, false}, {1, 1, 0, 5, false}, {3, 2, 0, 1, false}, {3, 1, 0, 4, false},
      {1, 2, 0, 5, false}, {3, 2, 1, 1, false}, {2, 2, 0, 4, false}, {2, 0, 0, 5, false},
      {3, 2, 2, 1, false}, {3, 0, 0, 5, false}, {3, 2, 3, 1, false}, {.endpoint = -1},},},
    /* 01111 */
    {false, true, 0, 16, 4, {4, 4, 4},
     {{0, 0, 0, 10, false}, {0, 1, 0, 10, false}, {0, 2, 0, 10, false}, {1, 0, 0, 4, false},
      {0, 0, 10, 6, true}, {1, 1, 0, 4, false}, {0, 1, 10, 6, true}, {1, 2, 0, 4, false},
      {0, 2, 10, 6, true}, {.endpoint = -1},},},
    /* 10010 */
    {false, true, 5, 8, 3, {6, 5, 5},
     {{0, 0, 0, 8, false}, {3, 1, 4, 1, false}, {2, 2, 4, 1, false}, {0, 1, 0, 8, false},
      {3, 2, 2, 1, false}, {2, 1, 4, 1, false}, {0, 2, 0, 8, false}, {3, 2, 3, 1, false},
      {3, 2, 4, 1, false}, {1, 0, 0, 6, false}, {2, 1, 0, 4, false}, {1, 1, 0, 5, false},
      {3, 2, 0, 1, false}, {3, 1, 0, 4, false}, {1, 2, 0, 5, false}, {3, 2, 1, 1, false},
      {2, 2, 0, 4, false}, {2, 0, 0, 6, false}, {3, 0, 0, 6, false}, {.endpoint = -1},},},
    /* 10011 */
    {.reserved = true},
    /* 10110 */
    {false, true, 5, 8, 3, {5, 6, 5},
     {{0, 0, 0, 8, false}, {3, 2, 0, 1, false}, {2, 2, 4, 1, false}, {0, 1, 0, 8, false},
      {2, 1, 5, 1, false}, {2, 1, 4, 1, false}, {0, 2, 0, 8, false}, {3, 1, 5, 1, false},
      {3, 2, 4, 1, false}, {1, 0, 0, 5, false}, {3, 1, 4, 1, false}, {2, 1, 0, 4, false},
      {1, 1, 0, 6, false}, {3, 1, 0, 4, false}, {1, 2, 0, 5, false}, {3, 2, 1, 1, false},
      {2, 2, 0, 4, false}, {2, 0, 0, 5, false}, {3, 2, 2, 1, false}, {3, 0, 0, 5, false},
      {3, 2, 3, 1, false}, {.endpoint = -1},},},
    /* 10111 */
    {.reserved = true},
    /* 11010 */
    {false, true, 5, 8, 3, {5, 5, 6},
     {{0, 0, 0, 8, false}, {3, 2, 1, 1, false}, {2, 2, 4, 1, false}, {0, 1, 0, 8, false},
      {2, 2, 5, 1, false}, {2, 1, 4, 1, false}, {0, 2, 0, 8, false}, {3, 2, 5, 1, false},
      {3, 2, 4, 1, false}, {1, 0, 0, 5, false}, {3, 1, 4, 1, false}, {2, 1, 0, 4, false},
      {1, 1, 0, 5, false}, {3, 2, 0, 1, false}, {3, 1, 0, 4, false}, {1, 2, 0, 6, false},
      {2, 2, 0, 4, false}, {2, 0, 0, 5, false}, {3, 2, 2, 1, false}, {3, 0, 0, 5, false},
      {3, 2, 3, 1, false}, {.endpoint = -1},},},
    /* 11011 */
    {.reserved = true},
    /* 11110 */
    {false, false, 5, 6, 3, {6, 6, 6},
     {{0, 0, 0, 6, false}, {3, 1, 4, 1, false}, {3, 2, 0, 1, false}, {3, 2, 1, 1, false},
      {2, 2, 4, 1, false}, {0, 1, 0, 6, false}, {2, 1, 5, 1, false}, {2, 2, 5, 1, false},
      {3, 2, 2, 1, false}, {2, 1, 4, 1, false}, {0, 2, 0, 6, false}, {3, 1, 5, 1, false},
      {3, 2, 3, 1, false}, {3, 2, 5, 1, false}, {3, 2, 4, 1, false}, {1, 0, 0, 6, false},
      {2, 1, 0, 4, false}, {1, 1, 0, 6, false}, {3, 1, 0, 4, false}, {1, 2, 0, 6, false},
      {2, 2, 0, 4, false}, {2, 0, 0, 6, false}, {3, 0, 0, 6, false}, {.endpoint = -1},},},
    /* 11111 */
    {.reserved = true},
};

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): a swap fails every Mesa oracle check
static inline int32_t BC6H_signExtend(uint32_t value, uint32_t bits) {
    assert(bits > 0 && bits <= 32);
    const uint32_t shift = 32 - bits;
    // the arithmetic right shift is the sign extension; clang and gcc define it on negatives
    return (int32_t)(value << shift) >> shift;  // NOLINT(bugprone-signed-bitwise)
}

// unquantize: scale an n-bit endpoint to the 16-bit range, rounding to the middle of each step
#define BC6H_UNSIGNED_EXACT_BITS 15   // 15+ unsigned bits already span the range
#define BC6H_SIGNED_EXACT_BITS 16
#define BC6H_UNQUANTIZE_SHIFT 15U
#define BC6H_UNQUANTIZE_ROUND 0x4000U
#define BC6H_UNSIGNED_MAX 0xffff
#define BC6H_SIGNED_MAGNITUDE_MAX 0x7fff

// value >= 0 and < 2^bits, so the shifts are on non-negative values done unsigned
static inline int32_t BC6H_unquantizeMagnitude(int32_t value, uint32_t bits) {
    assert(value >= 0 && bits >= 1);
    const uint32_t scaled = ((uint32_t)value << BC6H_UNQUANTIZE_SHIFT) + BC6H_UNQUANTIZE_ROUND;
    return (int32_t)(scaled >> (bits - 1));
}

static inline int32_t BC6H_unquantizeUnsigned(int32_t value, uint32_t bits) {
    if (bits >= BC6H_UNSIGNED_EXACT_BITS || value == 0) {
        return value;
    }
    if (value == (int32_t)((1U << bits) - 1)) {
        return BC6H_UNSIGNED_MAX;
    }
    return BC6H_unquantizeMagnitude(value, bits);
}

static inline int32_t BC6H_unquantizeSigned(int32_t value, uint32_t bits) {
    if (bits >= BC6H_SIGNED_EXACT_BITS || value == 0) {
        return value;
    }
    const bool negative = value < 0;
    int32_t magnitude = negative ? -value : value;
    if (magnitude >= (int32_t)((1U << (bits - 1)) - 1)) {
        magnitude = BC6H_SIGNED_MAGNITUDE_MAX;
    } else {
        magnitude = BC6H_unquantizeMagnitude(magnitude, bits);
    }
    return negative ? -magnitude : magnitude;
}

// interpolated endpoint to fp16 bits: the 31/64 and 31/32 scales land on the largest finite half
#define BC6H_FINISH_SCALE 31
#define BC6H_FINISH_UNSIGNED_DIVISOR 64
#define BC6H_FINISH_SIGNED_DIVISOR 32
#define BC6H_HALF_SIGN 0x8000U

static inline uint16_t BC6H_finish(int32_t value, bool isSigned) {
    if (!isSigned) {
        return (uint16_t)(value * BC6H_FINISH_SCALE / BC6H_FINISH_UNSIGNED_DIVISOR);
    }
    if (value < 0) {
        const int32_t magnitude = (-value) * BC6H_FINISH_SCALE / BC6H_FINISH_SIGNED_DIVISOR;
        return (uint16_t)((uint32_t)magnitude | BC6H_HALF_SIGN);
    }
    return (uint16_t)(value * BC6H_FINISH_SCALE / BC6H_FINISH_SIGNED_DIVISOR);
}

// endpoints[subset * 2 + end][channel], unquantized to 16 bits
static inline void BC6H_readEndpoints(const BC6HMode* mode, BPTCReader* reader, bool isSigned,
                                      int32_t endpoints[4][3]) {
    uint32_t raw[4][3] = {{0}};
    const BC6HField* field = mode->fields;
    for (uint32_t i = 0; i < BC6H_FIELDS_MAX && field->endpoint >= 0; i++, field++) {
        uint32_t value = BPTC_take(reader, field->bits);
        if (field->reverse) {
            uint32_t reversed = 0;
            for (uint32_t bit = 0; bit < field->bits; bit++) {
                reversed |= ((value >> bit) & 1U) << (field->bits - 1 - bit);
            }
            value = reversed;
        }
        raw[field->endpoint][field->channel] |= value << field->shift;
    }
    assert(field->endpoint == -1);

    const uint32_t count = mode->partitionBits != 0 ? 4 : 2;
    const uint32_t mask = (1U << mode->endpointBits) - 1;
    // transformed modes store endpoints 1..3 as signed deltas from endpoint 0
    if (mode->transformed) {
        for (uint32_t end = 1; end < count; end++) {
            for (uint32_t channel = 0; channel < 3; channel++) {
                int32_t delta = BC6H_signExtend(raw[end][channel], mode->deltaBits[channel]);
                raw[end][channel] = (uint32_t)((int32_t)raw[0][channel] + delta) & mask;
            }
        }
    }

    for (uint32_t end = 0; end < count; end++) {
        for (uint32_t channel = 0; channel < 3; channel++) {
            if (isSigned) {
                int32_t value = BC6H_signExtend(raw[end][channel], mode->endpointBits);
                endpoints[end][channel] = BC6H_unquantizeSigned(value, mode->endpointBits);
            }
            else {
                endpoints[end][channel] =
                    BC6H_unquantizeUnsigned((int32_t)raw[end][channel], mode->endpointBits);
            }
        }
    }
}

#define BC6H_TEXEL_BYTES 8  // RGBA16F

// texel t of a 4x4 RGBA16F block whose rows are rowStride bytes apart
static inline uint16_t* BC6H_texel(uint8_t* texels, size_t rowStride, uint32_t texel) {
    assert(texel < BPTC_TEXELS);
    const size_t column = (size_t)(texel & 3U) * BC6H_TEXEL_BYTES;
    return (uint16_t*)(texels + ((size_t)(texel >> 2U) * rowStride) + column);
}

// texels: 4x4 RGBA16F (fp16 bit patterns), rows rowStride bytes apart (32 = packed), 2-aligned;
// alpha is always 1.0. Per-mode specialization (as BC7 does) measured no faster here, so it's
// one generic decode
#define BC6H_MODE_HIGH_BITS 0xeU  // the 5-bit mode's bits 1-3 select the mode row with bit 0

static inline void BPTCDecoder_decodeBC6HBlock(const uint8_t* block, uint8_t* texels,
                                               size_t rowStride, bool isSigned) {
    assert(rowStride >= 32 && rowStride % 2 == 0);
    assert(((uintptr_t)texels & 1U) == 0);
    BPTCReader reader = BPTC_reader(block);
    uint32_t modeIndex;
    if ((block[0] & 2U) != 0) {
        const uint32_t modeBits = BPTC_take(&reader, 5);
        modeIndex = (((modeBits >> 1U) & BC6H_MODE_HIGH_BITS) | (modeBits & 1U)) + 2;
    }
    else {
        modeIndex = BPTC_take(&reader, 2);
    }
    assert(modeIndex < 18);
    const BC6HMode* mode = &bc6hModes[modeIndex];

    // reserved modes decode to black per spec (Mesa writes alpha 0x0001 here, a Mesa bug)
    if (mode->reserved) {
        for (uint32_t texel = 0; texel < BPTC_TEXELS; texel++) {
            uint16_t* target = BC6H_texel(texels, rowStride, texel);
            target[0] = target[1] = target[2] = 0;
            target[3] = BPTC_FP16_ONE;
        }
        return;
    }

    int32_t endpoints[4][3];
    BC6H_readEndpoints(mode, &reader, isSigned, endpoints);

    const uint32_t subsets = mode->partitionBits != 0 ? 2 : 1;
    const uint32_t partition = BPTC_take(&reader, mode->partitionBits);
    const uint32_t subsetMap = BPTC_subsetMap(subsets, partition);
    const uint8_t* weights = BPTC_weights(mode->indexBits);
    const uint32_t indexCount = (BPTC_TEXELS * mode->indexBits) - subsets;
    assert(reader.consumed + indexCount == BPTC_BLOCK_BITS);
    const uint64_t indices = BPTC_expandIndices(BPTC_bits64(reader.bits, 0, indexCount),
                                                mode->indexBits, subsets, partition);
    const uint32_t indexMask = (1U << mode->indexBits) - 1;

    for (uint32_t texel = 0; texel < BPTC_TEXELS; texel++) {
        const uint32_t index = (uint32_t)(indices >> (texel * mode->indexBits)) & indexMask;
        const uint32_t subset = (subsetMap >> (texel * 2)) & 3U;
        assert(subset < subsets);
        const int32_t* endpoint0 = endpoints[(size_t)subset * 2];
        const int32_t* endpoint1 = endpoints[((size_t)subset * 2) + 1];
        uint16_t* target = BC6H_texel(texels, rowStride, texel);
        for (uint32_t channel = 0; channel < 3; channel++) {
            const int32_t value =
                BPTC_interpolate(endpoint0[channel], endpoint1[channel], weights[index]);
            target[channel] = BC6H_finish(value, isSigned);
        }
        target[3] = BPTC_FP16_ONE;
    }
}

#endif
