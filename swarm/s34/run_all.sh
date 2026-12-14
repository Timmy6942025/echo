#!/bin/sh
# Measure byte-exact size + throughput, baseline vs NEON, on 5 corpora x 3 modes.
D=/home/timmy/echo/swarm/s34
E=/home/timmy/echo
O=$D/results
mkdir -p "$O" "$O/streams"
CORPORA="telemetry.txt logs.txt json.txt source.txt english.txt"
LOG=$O/measurements.log
: > "$LOG"
for c in $CORPORA; do
  for m in lzs lz byte; do
    case $m in
      lzs) iters=3; reps=9 ;;
      lz)  iters=2; reps=9 ;;
      byte) iters=6; reps=9 ;;
    esac
    echo "=== $c $m ===" >> "$LOG"
    taskset -c 1 "$D/bin/base_harness" "$m" "$E/$c" "$O/streams/base_${m}_${c%.txt}.bin" "$iters" "$reps" >> "$LOG" 2>&1
    taskset -c 1 "$D/bin/neon_harness" "$m" "$E/$c" "$O/streams/neon_${m}_${c%.txt}.bin" "$iters" "$reps" >> "$LOG" 2>&1
    if cmp -s "$O/streams/base_${m}_${c%.txt}.bin" "$O/streams/neon_${m}_${c%.txt}.bin"; then
      echo "byte_exact=YES" >> "$LOG"
    else
      echo "byte_exact=NO" >> "$LOG"
    fi
    taskset -c 1 "$D/bin/base_verify" "$m" "$E/$c" "$O/streams/base_${m}_${c%.txt}.bin" >> "$LOG" 2>&1
    taskset -c 1 "$D/bin/neon_verify" "$m" "$E/$c" "$O/streams/neon_${m}_${c%.txt}.bin" >> "$LOG" 2>&1
  done
done
echo FINISHED >> "$LOG"
