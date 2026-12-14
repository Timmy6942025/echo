#!/bin/sh
cd /home/timmy/echo
S=/home/timmy/echo/swarm/s26
CONFS="
default
hb=11,c=4,m=5,lazy=2,r=8,ins=4,hb8=8,of=2
hb=12,c=4,m=4,lazy=1,r=4,ins=8,hb8=4,of=0
hb=13,c=3,m=4,lazy=1,r=4,ins=16,hb8=4,of=0
hb=14,c=2,m=3,lazy=1,r=4,ins=16,hb8=4,of=0
hb=12,c=4,m=4,lazy=2,r=8,ins=8,hb8=4,of=0
hb=11,c=4,m=4,lazy=1,r=8,ins=4,hb8=4,of=0
hb=12,c=4,m=3,lazy=1,r=4,ins=8,hb8=4,of=2
"
for b in hz_o0 hz_o1; do
  echo "##### $b #####"
  i=0
  echo "$CONFS" | while read -r conf; do
    [ -z "$conf" ] && continue
    args=""
    if [ "$conf" != "default" ]; then args=$(echo "$conf" | tr ',' ' '); fi
    echo "--- cfg$i: $conf"
    for f in telemetry.txt text.txt binary.bin; do
      sudo -n chrt -f 50 taskset -c 3 timeout 60 $S/$b "$f" $args
    done
    i=$((i+1))
  done
done
echo SWEEP3_DONE
