#!/bin/bash
# Agent 19 orchestrator. Compiles locally, tunes all corpora (2 at a time to
# avoid saturating the shared Pi), verifies winners, regenerates RESULTS.md.
set -u
D=/home/timmy/echo/swarm/s19
E=/home/timmy/echo
cd "$D" || exit 1
mkdir -p results out logs
gcc -O3 -march=native -std=c11 -Wall -Wextra -o tune tune.c fastlz.c -l:libzstd.so.1 || exit 1
gcc -O3 -march=native -std=c11 -Wall -Wextra -o verify verify.c fastlz.c || exit 1

CORPORA=(telemetry.txt tele2.txt logs.txt json.txt csv.txt text.txt source.txt english.txt binary.bin random.bin)

i=0
for c in "${CORPORA[@]}"; do
    if [ -s "$D/results/$c.txt" ] && [ -s "$D/out/$c.flz" ]; then
        echo "skip $c (already tuned)"
        continue
    fi
    while [ "$(jobs -rp | wc -l)" -ge 2 ]; do wait -n; done
    ( ./tune "$E/$c" "$D/results/$c.txt" "$D/out/$c.flz" > "$D/logs/$c.log" 2>&1;
      echo "$c rc=$?" >> "$D/logs/progress.txt" ) &
    i=$((i+1))
done
wait
echo "launched $i tuner jobs"

: > "$D/verify.txt"
for c in "${CORPORA[@]}"; do
    if [ -s "$D/results/$c.txt" ]; then
        ./verify "$E/$c" "$D/out/$c.flz" >> "$D/verify.txt" 2>&1 || echo "VERIFY FAILED: $c" >> "$D/verify.txt"
    fi
done
python3 report.py
echo "done"
