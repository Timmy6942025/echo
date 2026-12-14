#!/bin/bash
cd /home/timmy/echo/swarm/s04
run() {
  printf '%-30s ' "$1"; shift
  sudo -n chrt -f 80 taskset -c 3 ./bench -i 10 hb=11 c=4 m=5 lazy=2 r=12 ins=4 hbytes=8 "$@" /home/timmy/echo/tele2.txt 2>&1 | tail -1 | sed 's/.*->//'
}
run ofexact=1 ofexact=1
run ofexact=3 ofexact=3
run nearrep=1 ofexact=3 nearrep=1
run m4 m=4 ofexact=3
run m6 m=6 ofexact=3
run ins8 ins=8 ofexact=3
run ins2 ins=2 ofexact=3
run lazy3 lazy=3 ofexact=3
run lazy1 lazy=1 ofexact=3
run hbytes4 hbytes=4 ofexact=3
