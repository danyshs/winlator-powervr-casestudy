#!/usr/bin/env bash
# Host tests for the BPTC decoders. Needs only clang; no device.
# Passes only if the build is warning-free AND every test prints its pass line.
set -u

here="$(cd "$(dirname "$0")" && pwd)"
include_dir="$here/.."  # bptc_decoder.h, bptc_image.h
oracle_dir="$here/oracle"  # Mesa's BPTC decoder (test-only)
build_dir="${TMPDIR:-/tmp}/bptc-tests"
mkdir -p "$build_dir" || exit 1

cc="${CC:-clang}"
# shellcheck disable=SC2054  # address,undefined is one -fsanitize value, not two elements
flags=(-std=c11 -g -O1 -Wall -Wextra -Werror -fsanitize=address,undefined
       -fno-sanitize-recover=all -I "$include_dir" -I "$oracle_dir")

status=0
for source in "$here"/test_*.c; do
    name="$(basename "$source" .c)"
    if ! "$cc" "${flags[@]}" "$source" -o "$build_dir/$name"; then
        echo "BUILD FAIL $name"
        status=1
        continue
    fi
    output="$("$build_dir/$name" 2>&1)"
    code=$?
    # exit 0 alone isn't proof: a sanitizer report or a missing pass line fails too
    if [ "$code" -ne 0 ] || ! grep -q "all checks passed" <<<"$output" \
        || grep -q "ERROR: AddressSanitizer\|runtime error:" <<<"$output"; then
        echo "FAIL $name (exit $code)"
        echo "$output"
        status=1
    else
        echo "ok   $name"
    fi
done
exit $status
