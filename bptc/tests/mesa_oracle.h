#ifndef BPTC_TESTS_MESA_ORACLE_H
#define BPTC_TESTS_MESA_ORACLE_H

// Mesa's BPTC decoder (tests/oracle, Mesa 26.2.6) as the reference the tests and the bench check
// against

#include <stdbool.h>
#include <stdint.h>

// the oracle is Mesa's file, unmodified: most of it (the compressor) is never called here, and
// Mesa doesn't build it with -Wextra (table sentinels, unsigned/int loop compares)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wextra"
#include "texcompress_bptc_tmp.h"  // IWYU pragma: export
#pragma clang diagnostic pop

// called through volatile pointers so clang-tidy's analyzer can't follow our calls into Mesa's
// decoder: it reports a NULL weights row for a mode-table combination Mesa never has (index
// selection with no second index set), and Mesa's file stays unmodified. The indirect call is
// noise next to a block decode. Each includer uses only some of them
__attribute__((unused)) static void (*const volatile mesaDecodeBC7Block)(
    int, int, const uint8_t*, uint8_t*, int) = decompress_rgba_unorm_block;
__attribute__((unused)) static void (*const volatile mesaDecodeBC6HBlock)(
    unsigned, unsigned, const uint8_t*, uint16_t*, unsigned, bool) = decompress_rgb_fp16_block;
__attribute__((unused)) static void (*const volatile mesaDecodeBC7Image)(
    int, int, const uint8_t*, int, uint8_t*, int) = decompress_rgba_unorm;
__attribute__((unused)) static void (*const volatile mesaDecodeBC6HImage)(
    int, int, const uint8_t*, int, uint16_t*, int, bool) = decompress_rgb_fp16;

#endif
