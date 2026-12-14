#!/bin/bash
# Build and run the page-fault benchmark.  Usage: ./run.sh [corpus] [reps]
set -e
cd /home/timmy/echo/swarm/s29
E=/home/timmy/echo
CF="-O3 -march=native -funroll-loops -flto -std=c11 -Wall -Wextra"

gcc $CF -Dcalloc=s29_calloc -Dmalloc=s29_malloc -I$E -c $E/echo.c -o echo_wrap.o
gcc -O2 -std=c11 -Wall -Wextra -I$E -c wrap.c -o wrap.o
gcc -O2 -std=c11 -Wall -Wextra -I$E -c bench.c -o bench.o
gcc -flto -o bench echo_wrap.o wrap.o bench.o -lm

CORPUS=${1:-$E/telemetry.txt}
REPS=${2:-5}
if command -v taskset >/dev/null; then
  taskset -c 1 ./bench "$CORPUS" "$REPS" > raw.csv
else
  ./bench "$CORPUS" "$REPS" > raw.csv
fi
echo "raw data: $PWD/raw.csv"
column -s, -t raw.csv 2>/dev/null | head -20 || head -20 raw.csv
