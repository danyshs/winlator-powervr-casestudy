import pathlib
import shutil
import subprocess
import sys

root = pathlib.Path(sys.argv[1])
runner = root / "tests" / "run.sh"
bptc = root / "bptc_decoder.h"
image = root / "bptc_image.h"

# (file, name, old, new): each old must match its file exactly once
mutants = [
    (bptc, "weights2 21->22", "{0, 21, 43, 64}", "{0, 22, 43, 64}"),
    (bptc, "weights4 55->56", "51, 55, 60, 64,}", "51, 56, 60, 64,}"),
    (bptc, "interpolate rounding", "#define BPTC_WEIGHT_ROUND 32", "#define BPTC_WEIGHT_ROUND 31"),
    (bptc, "partition table bit", "0x50505050, 0x40404040", "0x50505051, 0x40404040"),
    (
        bptc,
        "anchor3b entry",
        "    15,  8,  8,  3, 15, 15,  3,  8,",
        "    15,  8,  8,  3, 15, 15,  3,  9,",
    ),
    (
        bptc,
        "drop 3-subset anchor",
        "        return BPTC_insertZero(indices, ((high + 1) * indexBits) - 1);",
        "        return indices;",
    ),
    (bptc, "anchors unsorted", "if (low > high) {", "if (false) {"),
    (
        bptc,
        "texel 0 not anchor",
        "uint64_t indices = BPTC_insertZero(stored, indexBits - 1);",
        "uint64_t indices = stored;",
    ),
    (bptc, "BC7 mode1 pbits", "{2, 6, 0, 0, 6, 0, 0, 1, 3, 0}", "{2, 6, 0, 0, 6, 0, 1, 0, 3, 0}"),
    (bptc, "shared pbit per end", "pbitOffset + (end / 2)", "pbitOffset + (end % 2)"),
    (bptc, "expand shift", "((2 * bits) - BPTC_CHANNEL_BITS)", "((2 * bits) - 7)"),
    (bptc, "opaque alpha 254", "#define BC7_ALPHA_OPAQUE 255", "#define BC7_ALPHA_OPAQUE 254"),
    (bptc, "rotation 1 ignored", "if (rotation != 0) {", "if (rotation > 1) {"),
    (bptc, "rotation channel", "alphaChannel = rotation - 1;", "alphaChannel = rotation % 3;"),
    (
        bptc,
        "selector inverted",
        "selector != 0 ? ~alphaMask : alphaMask",
        "selector != 0 ? alphaMask : ~alphaMask",
    ),
    (
        bptc,
        "second set two anchors",
        "mode->alphaIndexBits, 1, 0);",
        "mode->alphaIndexBits, 2, 0);",
    ),
    (
        bptc,
        "BC7 reserved not zero",
        "memset(texels + ((size_t)row * rowStride), 0, 16);",
        "memset(texels + ((size_t)row * rowStride), 0xff, 16);",
    ),
    (bptc, "BC7 store column", "((size_t)(texel & 3U) * 4)", "((size_t)(texel & 3U) * 8)"),
    (bptc, "BC6H store column", "#define BC6H_TEXEL_BYTES 8", "#define BC6H_TEXEL_BYTES 4"),
    (
        bptc,
        "unquantize rounding",
        "#define BC6H_UNQUANTIZE_ROUND 0x4000U",
        "#define BC6H_UNQUANTIZE_ROUND 0x3fffU",
    ),
    (bptc, "unquantize max", "return BC6H_UNSIGNED_MAX;", "return BC6H_UNSIGNED_MAX - 1;"),
    (
        bptc,
        "signed clamp",
        "magnitude = BC6H_SIGNED_MAGNITUDE_MAX;",
        "magnitude = BC6H_SIGNED_MAGNITUDE_MAX - 1;",
    ),
    (
        bptc,
        "finish unsigned scale",
        "BC6H_FINISH_UNSIGNED_DIVISOR);",
        "(BC6H_FINISH_UNSIGNED_DIVISOR - 1));",
    ),
    (bptc, "finish sign bit", "| BC6H_HALF_SIGN", "| 0x0000U"),
    (
        bptc,
        "delta subtracts",
        "(int32_t)raw[0][channel] + delta) & mask",
        "(int32_t)raw[0][channel] - delta) & mask",
    ),
    (bptc, "no bit reverse", "if (field->reverse) {", "if (false && field->reverse) {"),
    (bptc, "BC6H table reverse", "{0, 0, 10, 2, true}", "{0, 0, 10, 2, false}"),
    (
        bptc,
        "signed no sign-extend",
        "int32_t value = BC6H_signExtend(raw[end][channel], mode->endpointBits);",
        "int32_t value = (int32_t)raw[end][channel];",
    ),
    (
        bptc,
        "reserved alpha 0",
        "            target[3] = BPTC_FP16_ONE;\n        }\n        return;",
        "            target[3] = 0;\n        }\n        return;",
    ),
    (
        bptc,
        "untransformed endpoints",
        "    if (mode->transformed) {",
        "    if (!mode->transformed) {",
    ),
    (image, "edge decodes in place", "if (inside) {", "if (true) {"),
    (
        image,
        "column clip off by one",
        "width - x < BPTC_IMAGE_BLOCK_TEXELS ? width - x : BPTC_IMAGE_BLOCK_TEXELS;",
        "width - x < BPTC_IMAGE_BLOCK_TEXELS ? width - x + 1 : BPTC_IMAGE_BLOCK_TEXELS;",
    ),
    (
        image,
        "row clip off by one",
        "height - y < BPTC_IMAGE_BLOCK_TEXELS ? height - y : BPTC_IMAGE_BLOCK_TEXELS;",
        "height - y < BPTC_IMAGE_BLOCK_TEXELS ? height - y - 1 : BPTC_IMAGE_BLOCK_TEXELS;",
    ),
    (
        image,
        "BC6H dst stride 4",
        "static inline void BPTCImage_decodeBC6H(const uint8_t* blocks, uint8_t* dst, int width,\n                                        int height, bool isSigned) {\n    BPTCImage_decode(blocks, dst, width, height, BPTC_IMAGE_BC6H_TEXEL_BYTES, isSigned,",
        "static inline void BPTCImage_decodeBC6H(const uint8_t* blocks, uint8_t* dst, int width,\n                                        int height, bool isSigned) {\n    BPTCImage_decode(blocks, dst, width, height, 4, isSigned,",
    ),
    (
        image,
        "BC6H always signed",
        "BPTCImage_decode(blocks, dst, width, height, BPTC_IMAGE_BC6H_TEXEL_BYTES, isSigned,",
        "BPTCImage_decode(blocks, dst, width, height, BPTC_IMAGE_BC6H_TEXEL_BYTES, true,",
    ),
    (
        image,
        "src row stride packed",
        "const size_t srcRowBytes = (size_t)blocksPerRow * BPTC_BLOCK_BYTES;",
        "const size_t srcRowBytes = BPTC_BLOCK_BYTES;",
    ),
    (
        image,
        "scratch row stride image",
        "decodeBlock(block, scratch, BPTC_IMAGE_BLOCK_TEXELS * texelBytes, isSigned);",
        "decodeBlock(block, scratch, dstRowBytes, isSigned);",
    ),
]

backups = {path: path.with_suffix(".h.bak") for path in (bptc, image)}
for path, backup in backups.items():
    shutil.copy(path, backup)
survivors = []
try:
    for path, name, old, new in mutants:
        source = backups[path].read_text()
        assert source.count(old) == 1, f"mutant '{name}' does not match exactly once"
        path.write_text(source.replace(old, new))
        result = subprocess.run([str(runner)], check=False, capture_output=True, text=True)
        path.write_text(source)
        killed = result.returncode != 0
        print(("killed   " if killed else "SURVIVED ") + name)
        if not killed:
            survivors.append(name)
finally:
    for path, backup in backups.items():
        shutil.copy(backup, path)
        backup.unlink()

print(f"{len(mutants) - len(survivors)}/{len(mutants)} killed")
sys.exit(1 if survivors else 0)
