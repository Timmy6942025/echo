#!/bin/bash
# Usage: ./run_bench.sh BIN OUT REPS
set -e
D=/home/timmy/echo/swarm/s16
E=/home/timmy/echo
BIN=$1
OUT=$2
REPS=${3:-9}
: > "$OUT"
for f in telemetry.txt tele2.txt logs.txt json.txt csv.txt text.txt source.txt english.txt binary.bin random.bin; do
  for prof in lz lzs; do
    (cd "$E" && "$BIN" "$f" "$REPS" "$prof") >> "$OUT"
  done
done
