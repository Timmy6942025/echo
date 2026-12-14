#!/bin/bash
# One-at-a-time parameter sweep from the primary config, tele2 only.
# Size is exact; enc speed is median of 3 (1 inner iter) for guidance only.
set -u
CORE=${CORE:-3}
F=/home/timmy/echo/tele2.txt
run() {
  local label="$1"; shift
  local out
  out=$(sudo -n chrt -f 80 taskset -c "$CORE" ./bench -i 1 "$@" "$F" 2>&1 | tail -1)
  printf '%-42s %s\n' "$label" "$out"
}
BASE="hb=11 c=4 m=5 lazy=2 r=8 ins=4 hbytes=8 ofexact=2"
echo "### BASE: $BASE"
run "base" $BASE
echo "### ofExact"
for v in 0 1 2 3; do run "ofexact=$v" $BASE ofexact=$v; done
echo "### nearRep"
for v in 0 1; do run "nearrep=$v" $BASE nearrep=$v; done
echo "### litCtx"
for v in 0 1; do run "ctx=$v" $BASE ctx=$v; done
echo "### hashBits"
for v in 9 10 11 12 13 14; do run "hb=$v" $BASE hb=$v; done
echo "### candidates"
for v in 2 3 4 6 8; do run "c=$v" $BASE c=$v; done
echo "### minMatch"
for v in 3 4 5 6 7 8; do run "m=$v" $BASE m=$v; done
echo "### lazy"
for v in 0 1 2 3; do run "lazy=$v" $BASE lazy=$v; done
echo "### reps"
for v in 2 4 8 12 16; do run "r=$v" $BASE r=$v; done
echo "### insLimit"
for v in 0 2 4 8 16 32; do run "ins=$v" $BASE ins=$v; done
echo "### hashBytes"
for v in 4 8; do run "hbytes=$v" $BASE hbytes=$v; done
echo "### maxMatch"
for v in 256 512 1024 2048 4096 8192; do run "mm=$v" $BASE mm=$v; done
