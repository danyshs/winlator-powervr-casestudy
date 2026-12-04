// Stand-in for Mesa's util/half_float.h. The oracle only calls the fp16 and unorm decoders, which
// never convert; the float/compressor paths that do abort here so a wrong call can't pass quietly.
#ifndef ORACLE_HALF_FLOAT_H
#define ORACLE_HALF_FLOAT_H

#include <stdint.h>
#include <stdlib.h>

#define FP16_ONE ((uint16_t) 0x3c00)

static inline float _mesa_half_to_float(uint16_t value) {
   (void)value;
   abort();
}

static inline uint16_t _mesa_float_to_half(float value) {
   (void)value;
   abort();
}

#endif
