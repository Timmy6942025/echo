#!/bin/sh
# Build baseline (core/ = pristine copies) and NEON (neon/ = modified copies).
set -e
D=/home/timmy/echo/swarm/s34
CFLAGS="-O3 -march=native -funroll-loops -std=gnu11 -Wall -Wextra"
mkdir -p "$D/bin" "$D/results"
REN_BASE="-DFLZ_compress=FLZ_compress_base -DFLZ_decompress=FLZ_decompress_base -DFLZ_defaults=FLZ_defaults_base -DFLZ_error=FLZ_error_base -DFLZ_stats=FLZ_stats_base -DFLZ_compressBound=FLZ_compressBound_base"
REN_NEON="-DFLZ_compress=FLZ_compress_neon -DFLZ_decompress=FLZ_decompress_neon -DFLZ_defaults=FLZ_defaults_neon -DFLZ_error=FLZ_error_neon -DFLZ_stats=FLZ_stats_neon -DFLZ_compressBound=FLZ_compressBound_neon"

gcc $CFLAGS -I"$D/core" -o "$D/bin/base_harness" "$D/bench_harness.c" "$D/core/fastlz.c" "$D/core/fb.c"
gcc $CFLAGS -I"$D/core" -o "$D/bin/base_verify" "$D/verify_harness.c" "$D/core/fastlz.c" "$D/core/fb.c"
gcc $CFLAGS -I"$D/neon" -o "$D/bin/neon_harness" "$D/bench_harness.c" "$D/neon/fastlz.c" "$D/neon/fb.c"
gcc $CFLAGS -I"$D/neon" -o "$D/bin/neon_verify" "$D/verify_harness.c" "$D/neon/fastlz.c" "$D/neon/fb.c"

gcc $CFLAGS $REN_BASE -I"$D/core" -c -o "$D/bin/flz_base.o" "$D/core/fastlz.c"
gcc $CFLAGS $REN_NEON -I"$D/neon" -c -o "$D/bin/flz_neon.o" "$D/neon/fastlz.c"
gcc $CFLAGS -I"$D/core" -o "$D/bin/ab_harness" "$D/ab_harness.c" "$D/bin/flz_base.o" "$D/bin/flz_neon.o"
echo built
