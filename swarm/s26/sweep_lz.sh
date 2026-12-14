#!/bin/sh
cd /home/timmy/echo
B=/home/timmy/echo/swarm/s26/bench_hz
for f in telemetry.txt text.txt binary.bin; do
  echo "== $f =="
  sudo -n chrt -f 50 taskset -c 3 timeout 90 $B $f hb=15,c=2,m=4,lazy=1,r=4,ins=32,hb8=4,of=0
  sudo -n chrt -f 50 taskset -c 3 timeout 90 $B $f hb=11,c=4,m=5,lazy=2,r=8,ins=4,hb8=8,of=2
  sudo -n chrt -f 50 taskset -c 3 timeout 90 $B $f hb=12,c=4,m=4,lazy=1,r=4,ins=8,hb8=4,of=0
done
echo SWEEP_DONE
