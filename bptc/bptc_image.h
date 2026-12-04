// Whole-image decode over bptc_decoder.h's block decoders: block placement and edge clipping,
// single-threaded. Per-block decode is pure and reentrant, so a caller that needs threads can
// split the block rows itself; the decode stays the same code on every thread.

#ifndef BPTC_IMAGE_H
#define BPTC_IMAGE_H

#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "bptc_decoder.h"

#define BPTC_IMAGE_BLOCK_TEXELS 4  // both formats: 4x4 texel blocks
#define BPTC_IMAGE_BC7_TEXEL_BYTES 4
#define BPTC_IMAGE_BC6H_TEXEL_BYTES 8

typedef void (*BptcBlockDecoder)(const uint8_t* block, uint8_t* texels, size_t rowStride,
                                 bool isSigned);

static void BPTCImage_decodeBC7Block(const uint8_t* block, uint8_t* texels, size_t rowStride,
                                     bool isSigned) {
    (void)isSigned;  // BC7 has one form; the uniform signature keeps one placement loop
    BPTCDecoder_decodeBC7Block(block, texels, rowStride);
}

static void BPTCImage_decodeBC6HBlock(const uint8_t* block, uint8_t* texels, size_t rowStride,
                                      bool isSigned) {
    BPTCDecoder_decodeBC6HBlock(block, texels, rowStride, isSigned);
}

// blocks: image blocks in raster order, (width+3)/4 blocks per row, BPTC_BLOCK_BYTES each.
// dst: width*height texels, texelBytes each, rows width*texelBytes apart. Interior blocks
// decode straight into dst with the image stride; blocks hanging over the right or bottom
// edge decode into a scratch block and copy only the visible texels.
static void BPTCImage_decode(const uint8_t* blocks, uint8_t* dst, int width, int height,
                             size_t texelBytes, bool isSigned, BptcBlockDecoder decodeBlock) {
    assert(blocks != NULL && dst != NULL);
    assert(width > 0 && height > 0);
    const int blocksPerRow = (width + BPTC_IMAGE_BLOCK_TEXELS - 1) / BPTC_IMAGE_BLOCK_TEXELS;
    const size_t srcRowBytes = (size_t)blocksPerRow * BPTC_BLOCK_BYTES;
    const size_t dstRowBytes = (size_t)width * texelBytes;
    // BC6H writes uint16 texels: every pointer we pass stays 2-aligned
    assert(texelBytes == BPTC_IMAGE_BC7_TEXEL_BYTES || (dstRowBytes % 2 == 0));

    uint8_t scratch[BPTC_TEXELS * BPTC_IMAGE_BC6H_TEXEL_BYTES];  // the larger texel, either format
    for (int blockY = 0; blockY < (height + 3) / BPTC_IMAGE_BLOCK_TEXELS; blockY++) {
        for (int blockX = 0; blockX < blocksPerRow; blockX++) {
            const uint8_t* block =
                blocks + ((size_t)blockY * srcRowBytes) + ((size_t)blockX * BPTC_BLOCK_BYTES);
            const int x = blockX * BPTC_IMAGE_BLOCK_TEXELS;
            const int y = blockY * BPTC_IMAGE_BLOCK_TEXELS;
            const bool inside =
                (x + BPTC_IMAGE_BLOCK_TEXELS) <= width && (y + BPTC_IMAGE_BLOCK_TEXELS) <= height;
            if (inside) {
                uint8_t* dstRow = dst + ((size_t)y * dstRowBytes) + ((size_t)x * texelBytes);
                decodeBlock(block, dstRow, dstRowBytes, isSigned);
            } else {
                decodeBlock(block, scratch, BPTC_IMAGE_BLOCK_TEXELS * texelBytes, isSigned);
                const int visibleColumns =
                    width - x < BPTC_IMAGE_BLOCK_TEXELS ? width - x : BPTC_IMAGE_BLOCK_TEXELS;
                const int visibleRows =
                    height - y < BPTC_IMAGE_BLOCK_TEXELS ? height - y : BPTC_IMAGE_BLOCK_TEXELS;
                const size_t copyBytes = (size_t)visibleColumns * texelBytes;
                for (int row = 0; row < visibleRows; row++) {
                    const uint8_t* srcRow =
                        scratch + (size_t)row * BPTC_IMAGE_BLOCK_TEXELS * texelBytes;
                    uint8_t* dstRow =
                        dst + (((size_t)y + row) * dstRowBytes) + ((size_t)x * texelBytes);
                    memcpy(dstRow, srcRow, copyBytes);
                }
            }
        }
    }
}

// BC7 -> width*height RGBA8, rows width*4 bytes apart
static inline void BPTCImage_decodeBC7(const uint8_t* blocks, uint8_t* dst, int width,
                                       int height) {
    BPTCImage_decode(blocks, dst, width, height, BPTC_IMAGE_BC7_TEXEL_BYTES, false,
                     BPTCImage_decodeBC7Block);
}

// BC6H -> width*height RGBA16F (fp16 bit patterns), rows width*8 bytes apart
static inline void BPTCImage_decodeBC6H(const uint8_t* blocks, uint8_t* dst, int width,
                                        int height, bool isSigned) {
    BPTCImage_decode(blocks, dst, width, height, BPTC_IMAGE_BC6H_TEXEL_BYTES, isSigned,
                     BPTCImage_decodeBC6HBlock);
}

#endif
