#!/bin/bash
# Interleaved A/B decode benchmark: same core, alternating binaries,
# multiple sweeps, median-of-ratios via awk.
set -e
cd /home/timmy/echo
A=/home/timmy/echo/swarm/s05/bench_base
B=${2:-/home/timmy/echo/swarm/s05/bench_v1}
REPS=${3:-80}
ROUNDS=${4:-3}
SWEEPS=${5:-3}
CORP="english.txt source.txt text.txt csv.txt json.txt logs.txt telemetry.txt tele2.txt random.bin binary.bin numeric.bin bitstream.bin segments.bin walk16.bin num_multisensor.bin num_sine_noise.bin num_staircase.bin num_walk_pm1.bin num_walk_pm2.bin"
echo "A=$A B=$B reps=$REPS rounds=$ROUNDS sweeps=$SWEEPS"
for f in $CORP; do
  echo -n "$(printf '%-20s' "$f") "
  for s in $(seq 1 "$SWEEPS"); do
    a=$(taskset -c 0 "$A" "$f" "$REPS" "$ROUNDS" | sed 's/.*dec //; s/ MB.*//')
    b=$(taskset -c 0 "$B" "$f" "$REPS" "$ROUNDS" | sed 's/.*dec //; s/ MB.*//')
    printf "a=%s b=%s r=%s  " "$a" "$b" "$(awk -v a="$a" -v b="$b" 'BEGIN{printf "%.3f", b/a}')"
  done
  echo
done
