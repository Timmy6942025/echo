#!/bin/bash
set -e
cd /home/timmy/echo/swarm/s15
C="-O3 -march=native -funroll-loops -std=gnu11 -Wall -Wextra -Wno-unused-parameter"
gcc $C -U__ARM_NEON -c fastlz.c -o build/opt_scalar.o
gcc $C bench_pair.c build/base_nolto.o build/opt_scalar.o -o build/bench_pair_scalar
F="/home/timmy/echo/telemetry.txt /home/timmy/echo/tele2.txt /home/timmy/echo/logs.txt /home/timmy/echo/json.txt /home/timmy/echo/csv.txt /home/timmy/echo/text.txt /home/timmy/echo/source.txt /home/timmy/echo/english.txt /home/timmy/echo/binary.bin /home/timmy/echo/random.bin"
for p in lz lzs; do
  taskset -c 2 ./build/bench_pair_scalar $p 25 $F > out/final/scalar_$p.txt 2>&1
done
echo DONE > out/final/scalar_done.txt
