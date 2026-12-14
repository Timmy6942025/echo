#!/bin/sh
cd /home/timmy/echo
for b in hz_o0 hz_o1 hz_o2 hz_o3; do
  echo "===== $b ====="
  for f in telemetry.txt text.txt binary.bin; do
    sudo -n chrt -f 50 taskset -c 3 timeout 60 /home/timmy/echo/swarm/s26/$b $f
  done
done
echo ORDER_SWEEP_DONE
