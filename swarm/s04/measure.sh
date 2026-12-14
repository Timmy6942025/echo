#!/bin/bash
# Measure RT-pinned median-of-3 (10 inner iters) size+speed for given configs.
# Usage: ./measure.sh "cfg1" "cfg2" ...   (reads configs from stdin if none given)
set -u
CORE=${CORE:-3}
FILES="telemetry.txt tele2.txt text.txt binary.bin random.bin"
if [ "$#" -gt 0 ]; then CFGS=("$@"); else mapfile -t CFGS; fi
for cfg in "${CFGS[@]}"; do
  echo "### $cfg"
  for f in $FILES; do
    out=$(sudo -n chrt -f 80 taskset -c "$CORE" ./bench -i 10 $cfg "/home/timmy/echo/$f" 2>&1 | tail -1)
    printf '%-16s %s\n' "$f" "$out"
  done
done
