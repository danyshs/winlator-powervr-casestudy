# BC6H/BC7 (BPTC) decoder

A single-file C11 decoder for BC6H (HDR, half-float) and BC7 (high-quality RGBA), the two BC
formats with the heaviest decode cost. It came out of the [PowerVR case study](../README.md):
the Pixel's GPU has no BPTC path at all, so the graphics layer had to decode these formats on the
CPU before upload, and Mesa's decoder was the obvious starting point to beat.

- `bptc_decoder.h`: whole-block decode, one function per format. BC7 is specialized per mode
  through a per-block palette; all 16 indices come out of one 64-bit field with the anchor bits
  re-inserted. Pure and reentrant, so callers can split work across threads freely.
- `bptc_image.h`: whole-image decode over the block decoder. Interior blocks decode straight
  into the destination; blocks hanging over an edge go through a scratch block and copy only the
  visible texels. Single-threaded.

## Verify it

Everything below runs with a bare `clang`; no device, no build system.

```sh
./tests/run.sh                  # ASan+UBSan, -Werror, bit-exact vs Mesa's decoder
python3 tests/mutate_bptc_decoder.py .   # 37/37 injected faults must fail the tests
cc -std=c11 -O2 -I . -I tests/oracle tests/bench_bptc.c -o /tmp/bench && /tmp/bench
```

- `tests/run.sh` decodes random payloads for every BC7 mode plus reserved mode, and all 18 BC6H
  mode patterns in both signs, and compares against Mesa's reference decoder (vendored under
  `tests/oracle/`, MIT). Whole images of sizes that clip on no edge, one edge, both edges, and
  exact block multiples go through the same comparison. Buffers are exact-size, so a placement
  error is an ASan report, not a wrong pixel.
- The mutation gate injects 37 faults into the decoders one at a time (a wrong table entry, a
  rounded constant, a mis-clipped edge, an in-place decode that overruns) and requires every one
  to fail a test. This is the trip test for the suite: a mutant that survives means a behavior
  no test can see.
- The bench reports single-threaded throughput against Mesa on the same machine. On the Apple
  M5 it was written on (best of 5, 2048x2048 random, 2026-12-04): BC6H 232.8 vs Mesa's 171.7
  MPix/s, BC7 302.6 vs 187.1, and per-mode BC7 between 1.4 and 3.3x Mesa. Real textures land
  wherever their mode mix puts them.

One documented divergence on purpose: for the reserved BC6H modes, Mesa stores `1.0f` into a
`uint16_t` (alpha comes out as 0x0001 instead of fp16 1.0). This decoder follows the spec and
writes 0x3c00; the test pins Mesa's buggy value separately so a Mesa fix shows up as a diff here.

## Files

- `bptc_decoder.h` - the block decoders
- `bptc_image.h` - block placement, edge clipping, whole-image entry points
- `tests/run.sh` - test gate; fails on a sanitizer report or a missing pass line, not just exit codes
- `tests/test_bptc_decoder.c` - differential tests against the Mesa oracle
- `tests/bench_bptc.c` - throughput bench, Mesa vs ours
- `tests/mutate_bptc_decoder.py` - fault-injection gate over both headers
- `tests/oracle/` - Mesa 26.2.6's BPTC decoder, unmodified, test-only

## License

MIT (see [LICENSE](LICENSE)). `tests/oracle/texcompress_bptc_tmp.h` and the stand-ins in
`tests/oracle/util/` are Mesa's, under their own MIT notice, used unmodified as the test oracle;
they are never compiled into anything but the tests.
