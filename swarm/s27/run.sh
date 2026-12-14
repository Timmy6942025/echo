#!/bin/bash
# Agent 27: build RLE/zero-run prefilter wrapper, validate round trips, benchmark.
set -e
D=/home/timmy/echo/swarm/s27
E=/home/timmy/echo
CFLAGS="-O3 -std=gnu11 -Wall -Wextra -Wno-unused-parameter -mtune=cortex-a72"
mkdir -p "$D/build" "$D/out"

gcc $CFLAGS -I"$D" -c "$D/rlewrap.c" -o "$D/build/rlewrap.o"
gcc $CFLAGS -I"$D" "$D/rzfuzz.c" "$D/build/rlewrap.o" "$D/fastlz.c" -o "$D/build/rzfuzz"
gcc $CFLAGS -I"$D" "$D/wrapbench.c" "$D/build/rlewrap.o" "$D/fastlz.c" -o "$D/build/wrapbench"

echo "== round-trip fuzz =="
taskset -c 1 "$D/build/rzfuzz"

echo "== corpus benchmark =="
F="$E/telemetry.txt $E/tele2.txt $E/logs.txt $E/json.txt $E/csv.txt \
$E/text.txt $E/source.txt $E/english.txt $E/binary.bin $E/random.bin \
$E/num_staircase.bin $E/num_walk_pm1.bin $E/num_multisensor.bin"
taskset -c 1 "$D/build/wrapbench" "$D/out" $F | tee "$D/out/bench.txt"
