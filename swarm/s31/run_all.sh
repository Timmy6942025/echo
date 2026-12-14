#!/bin/bash
# Build and run everything: correctness fuzzing + full corpus benchmark.
set -e
cd "$(dirname "$0")"

CC=${CC:-gcc}
CFLAGS="-O3 -march=native -funroll-loops -std=c11"

echo "== building =="
$CC $CFLAGS -c -o fastlz_ref.o fastlz_ref.c
$CC $CFLAGS -c -o fastlz_fse.o fastlz_fse.c
$CC $CFLAGS -o bench_ref bench.c fastlz_ref.o -lm
$CC $CFLAGS -o bench_fse bench.c fastlz_fse.o -lm
$CC $CFLAGS -o fuzz_ref fuzz.c fastlz_ref.o -lm
$CC $CFLAGS -o fuzz_fse fuzz.c fastlz_fse.o -lm

echo "== fuzz: baseline (canonical Huffman) =="
./fuzz_ref 12345 3000
echo "== fuzz: FSE literal coder =="
./fuzz_fse 12345 3000

echo "== corpus benchmark + RESULTS.md =="
python3 measure.py
