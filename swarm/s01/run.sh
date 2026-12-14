#!/bin/bash
# usage: ./run.sh BINARY REPS OUTDIR
set -e
cd /home/timmy/echo
BIN=$1
REPS=${2:-3}
OUT=${3:-/home/timmy/echo/swarm/s01/out}
mkdir -p "$OUT"
for f in telemetry.txt tele2.txt text.txt binary.bin; do
    "$BIN" "$f" "$REPS" "$OUT/$(basename "$BIN")_$f.enc"
done
