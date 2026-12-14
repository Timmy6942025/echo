#!/bin/sh
# s32: rebuild harnesses after the adaptive-offset change.
set -e
cd "$(dirname "$0")"
CFLAGS="-O3 -march=native -funroll-loops -std=c11 -Wall"

gcc $CFLAGS -c fastlz_base.c -o flz_base.o
gcc $CFLAGS bench.c flz_base.o -o bench_base

gcc $CFLAGS -DFLZ_NR_BITS=4 -c fastlz.c -o flz_opt4.o
gcc $CFLAGS bench.c flz_opt4.o -o bench_opt4

gcc $CFLAGS -DFLZ_NR_BITS=5 -c fastlz.c -o flz_opt5.o
gcc $CFLAGS bench.c flz_opt5.o -o bench_opt5

gcc $CFLAGS -DFLZ_NR_BITS=3 -c fastlz.c -o flz_opt3.o
gcc $CFLAGS bench.c flz_opt3.o -o bench_opt3

echo built
