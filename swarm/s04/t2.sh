#!/bin/bash
cd /home/timmy/echo/swarm/s04
run() {
  printf '%-64s ' "$*"
  sudo -n chrt -f 80 taskset -c 3 ./bench -i 10 "$@" /home/timmy/echo/tele2.txt 2>&1 | tail -1 | sed 's/.*->//'
}
run hb=11 c=4 m=5 lazy=2 r=12 ins=4 hbytes=8 ofexact=3
run hb=11 c=4 m=5 lazy=2 r=12 ins=4 hbytes=8 ofexact=0
run hb=11 c=4 m=5 lazy=2 r=8 ins=4 hbytes=8 ofexact=2
run hb=11 c=6 m=5 lazy=2 r=12 ins=4 hbytes=8 ofexact=0
run hb=11 c=6 m=5 lazy=2 r=8 ins=4 hbytes=8 ofexact=0
