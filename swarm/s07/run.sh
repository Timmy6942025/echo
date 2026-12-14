#!/bin/bash
# A/B build + paired benchmark of baseline vs optimized fastlz.c.
# Usage: ./run.sh [tag] [K]
set -e
D=/home/timmy/echo/swarm/s07
E=/home/timmy/echo
CFLAGS="-O3 -std=gnu11 -Wall -Wextra -Wno-unused-parameter -mtune=cortex-a72"
mkdir -p "$D/out" "$D/build"
TAG=${1:-run}
K=${2:-8}
mkdir -p "$D/build/baseinc"
cp "$D/base/fastlz.c" "$D/base/fastlz.h" "$D/build/baseinc/"
gcc $CFLAGS -I"$D/build/baseinc" -c "$D/build/baseinc/fastlz.c" -o "$D/build/base.raw.o"
gcc $CFLAGS -I"$D" -c "$D/fastlz.c" -o "$D/build/opt.raw.o"
SYMS="FLZ_compress FLZ_compressBound FLZ_decompress FLZ_defaults FLZ_error FLZ_stats"
A=""; B=""
for s in $SYMS; do A="$A --redefine-sym $s=b_$s"; B="$B --redefine-sym $s=o_$s"; done
objcopy $A "$D/build/base.raw.o" "$D/build/base.o"
objcopy $B "$D/build/opt.raw.o" "$D/build/opt.o"
gcc $CFLAGS -I"$D" "$D/bench2.c" "$D/build/base.o" "$D/build/opt.o" -o "$D/build/bench2"
mkdir -p "$D/out/$TAG"
F="$E/telemetry.txt $E/tele2.txt $E/logs.txt $E/json.txt $E/csv.txt $E/text.txt $E/source.txt $E/english.txt $E/binary.bin $E/random.bin"
taskset -c 1 "$D/build/bench2" "$K" "$D/out/$TAG" $F | tee "$D/out/$TAG/paired.txt"
