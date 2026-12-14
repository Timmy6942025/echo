#!/bin/sh
# Agent 18: build, verify byte-exact round trips, and benchmark.
set -e
cd "$(dirname "$0")"
cp /home/timmy/echo/telemetry.txt /home/timmy/echo/tele2.txt \
   /home/timmy/echo/text.txt /home/timmy/echo/binary.bin .
make
echo "== quick size / round-trip check (4 threads) =="
FB_QUICK=1 FB_THREADS=4 ./bench
echo "== timed benchmark (4 threads, 15 reps, median) =="
FB_THREADS=4 ./bench
