#!/bin/bash
# usage: icount.sh FILE  -- prints base/opt callgrind instruction totals
set -e
cd /home/timmy/echo/swarm/s06
f=$1
cb=$(valgrind --tool=callgrind --callgrind-out-file=/tmp/icb.out ./onecomp /home/timmy/echo/$f base 2>/dev/null)
co=$(valgrind --tool=callgrind --callgrind-out-file=/tmp/ico.out ./onecomp /home/timmy/echo/$f opt 2>/dev/null)
ib=$(grep -m1 '^summary:' /tmp/icb.out | awk '{print $2}')
io=$(grep -m1 '^summary:' /tmp/ico.out | awk '{print $2}')
awk -v f="$f" -v cb="$cb" -v co="$co" -v ib="$ib" -v io="$io" \
 'BEGIN{printf "%-14s sz %8s/%8s  instr %12d/%12d  speedup %.4fx\n", f, cb, co, ib, io, ib/io}'
