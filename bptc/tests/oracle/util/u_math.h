// Stand-in for Mesa's util/u_math.h: only what texcompress_bptc_tmp.h uses, copied verbatim
// from Mesa 26.2.6 (src/util/macros.h, src/util/u_math.h; MIT, see ../README.md).
// Mesa's copyright lines for the copied parts: u_math.h Copyright 2008 VMware, Inc.;
// macros.h Copyright © 2014 Intel Corporation.
#ifndef ORACLE_U_MATH_H
#define ORACLE_U_MATH_H

#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define MIN2( A, B )   ( (A)<(B) ? (A) : (B) )
#define MAX2( A, B )   ( (A)>(B) ? (A) : (B) )

static inline int64_t
util_mask_sign_extend(uint64_t val, unsigned width)
{
   assert(width > 0 && width <= 64);
   unsigned shift = 64 - width;
   return (int64_t)(val << shift) >> shift;
}

static inline int64_t
util_sign_extend(uint64_t val, unsigned width)
{
   assert(width == 64 || val < (UINT64_C(1) << width));
   return util_mask_sign_extend(val, width);
}

#endif
