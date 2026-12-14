#!/bin/sh
# s32: build baseline and NR_BITS variants of the benchmark harness.
set -e
cd "$(dirname "$0")"
CFLAGS="-O3 -march=native -funroll-loops -std=c11 -Wall"

gcc $CFLAGS -c fastlz_base.c -o flz_base.o
gcc $CFLAGS bench.c flz_base.o -o bench_base

for n in 3 4 5 6; do
  gcc $CFLAGS -DFLZ_NR_BITS=$n -c fastlz.c -o flz_$n.o
  gcc $CFLAGS bench.c flz_$n.o -o bench_$n
done
echo built
