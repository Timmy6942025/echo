#!/bin/bash
# Agent 39: run the minMatch sweep. Size is exact; encode MB/s is the median
# of three batches of 20 compressions. Pinned+RT scheduled for stable timings.
set -u
CORE=${CORE:-3}
E=/home/timmy/echo
FILES="$E/telemetry.txt $E/tele2.txt $E/text.txt $E/binary.bin $E/random.bin"

echo "=== zstd -1 reference sizes ==="
for f in $FILES; do
    z=$(zstd -1 -q -c "$f" | wc -c)
    printf 'ZSTD m=-1 file=%s n=%s cs=%s\n' "$f" "$(wc -c < "$f")" "$z"
done

echo "=== fastlz minMatch sweep (primary config) ==="
for m in 2 3 4 5 6 7; do
    sudo -n chrt -f 80 taskset -c "$CORE" ./bench -i 20 m=$m $FILES
done
