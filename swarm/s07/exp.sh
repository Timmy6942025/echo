#!/bin/bash
# exp.sh SRC TAG [K] -- benchmark a candidate source against the frozen baseline
set -e
D=/home/timmy/echo/swarm/s07
E=/home/timmy/echo
SRC=${1:-$D/fastlz.c}
TAG=${2:-exp}
K=${3:-6}
CFLAGS="-O3 -std=gnu11 -Wall -Wextra -Wno-unused-parameter -mtune=cortex-a72"
mkdir -p "$D/build" "$D/out/$TAG"
gcc $CFLAGS -I"$D/build/baseinc" -c "$D/build/baseinc/fastlz.c" -o "$D/build/base.raw.o"
gcc $CFLAGS -I"$D" -c "$SRC" -o "$D/build/opt.raw.o"
SYMS="FLZ_compress FLZ_compressBound FLZ_decompress FLZ_defaults FLZ_error FLZ_stats"
A=""; B=""
for s in $SYMS; do A="$A --redefine-sym $s=b_$s"; B="$B --redefine-sym $s=o_$s"; done
objcopy $A "$D/build/base.raw.o" "$D/build/base.o"
objcopy $B "$D/build/opt.raw.o" "$D/build/opt.o"
gcc $CFLAGS "$D/bench2.c" "$D/build/base.o" "$D/build/opt.o" -o "$D/build/bench2"
F="$E/telemetry.txt $E/tele2.txt $E/logs.txt $E/json.txt $E/csv.txt $E/text.txt $E/source.txt $E/english.txt $E/binary.bin $E/random.bin"
taskset -c 1 "$D/build/bench2" "$K" "$D/out/$TAG" $F > "$D/out/$TAG/paired.txt"
tail -n +1 "$D/out/$TAG/paired.txt"
echo "=== aggregate ==="
python3 "$D/analyze.py" "$D/out/$TAG/paired.txt"
