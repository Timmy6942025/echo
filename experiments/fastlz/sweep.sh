#!/bin/bash
# Sweep representative configurations. Each bench run reports the median of
# three repeats (each repeat = N inner compressions). Run under RT pinning to
# reduce noise from other work on the Pi.
set -u
cd "$(dirname "$0")"
CORE=${CORE:-3}
N=${N:-5}
CONFIGS=(
 "hb=11 c=1 m=4 lazy=1 r=4 ins=0 hbytes=4 ofexact=0"
 "hb=11 c=2 m=5 lazy=2 r=8 ins=2 hbytes=8 ofexact=3"
 "hb=11 c=4 m=5 lazy=2 r=8 ins=4 hbytes=8 ofexact=2"
 "hb=11 c=4 m=5 lazy=2 r=12 ins=4 hbytes=8 ofexact=3"
 "hb=13 c=4 m=5 lazy=2 r=8 ins=2 hbytes=8 ofexact=2"
 "hb=15 c=4 m=5 lazy=2 r=16 ins=2 hbytes=8 ofexact=1"
 "hb=15 c=2 m=4 lazy=1 r=4 ins=32 hbytes=4 ofexact=0"
 "hb=11 c=8 m=5 lazy=2 r=8 ins=4 hbytes=8 ofexact=3"
 "hb=12 c=4 m=4 lazy=1 r=4 ins=8 hbytes=4 ofexact=0"
 "hb=13 c=2 m=4 lazy=1 r=4 ins=32 hbytes=4 ofexact=0"
)
for cfg in "${CONFIGS[@]}"; do
  echo "### $cfg"
  for f in telemetry.txt tele2.txt text.txt binary.bin random.bin; do
    out=$(sudo -n chrt -f 80 taskset -c "$CORE" ./bench -i "$N" $cfg "/home/timmy/echo/$f" 2>&1 | tail -1)
    printf '%-14s %s\n' "$f" "$out"
  done
done
