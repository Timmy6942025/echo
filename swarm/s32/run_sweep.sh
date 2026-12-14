#!/bin/sh
# s32: full offset-coding sweep on all 10 corpora, one pass per NR_BITS build.
set -u
cd /home/timmy/echo/swarm/s32
CORP="/home/timmy/echo/telemetry.txt /home/timmy/echo/tele2.txt /home/timmy/echo/logs.txt /home/timmy/echo/json.txt /home/timmy/echo/csv.txt /home/timmy/echo/text.txt /home/timmy/echo/source.txt /home/timmy/echo/english.txt /home/timmy/echo/binary.bin /home/timmy/echo/random.bin"
./bench_base 1 $CORP < configs_lz.txt > sweep_base.txt 2> sweep_base.err
for n in 3 4 5 6; do
  ./bench_$n 1 $CORP < configs_lz.txt > sweep_nr$n.txt 2> sweep_nr$n.err
done
echo DONE > sweep.done
