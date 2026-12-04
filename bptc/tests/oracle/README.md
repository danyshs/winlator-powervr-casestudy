# BPTC test oracle

`texcompress_bptc_tmp.h` is Mesa's BC6H/BC7 decoder, copied unmodified from Mesa 26.2.6
(commit 8e87a503ebd91408c88596d1b9eeb5f4c0b2088d, `src/util/format/`). It is MIT licensed;
the notice is at the top of the file (Copyright (C) 2014 Intel Corporation). Test-only: it is
never built into anything but the tests.

`util/` holds stand-ins for the four Mesa headers it includes, with only the definitions it
uses, copied verbatim. The half-float converters abort because the oracle calls only the fp16
and unorm paths.

Known oracle divergence: for a reserved BC6H mode Mesa's fp16 path stores `1.0f` into a
`uint16_t`, so alpha is 0x0001 instead of 1.0 (0x3c00). This decoder writes 0x3c00, and the
test checks that case separately instead of comparing it to Mesa.
