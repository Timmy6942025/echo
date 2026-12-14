#!/bin/bash
cd /home/timmy/echo/swarm/s17
LOG=bench_ab4_results.txt
: > "$LOG"
echo "START $(date) load=$(cut -d' ' -f1-3 /proc/loadavg)" >> "$LOG"
bash ./bldab4.sh fb_base.c ab4_sanity >> "$LOG" 2>&1
bash ./bldab4.sh fb_opt.c  ab4_opt >> "$LOG" 2>&1
bash ./bldab4.sh fb_opt.c  ab4_opt_sk -DSHIFTK=1 >> "$LOG" 2>&1
echo BUILT >> "$LOG"
run() { echo "RUN $1 $2 reps=$3 bat=$4 $(date +%T)" >> "$LOG";
        timeout 115 taskset -c 0 "./$1" "/home/timmy/echo/$2" "$3" "$4" >> "$LOG" 2>&1; }
for b in ab4_sanity ab4_opt ab4_opt_sk; do
  run $b telemetry.txt 15 4
  run $b tele2.txt 15 3
  run $b binary.bin 9 2
done
echo "END $(date)" >> "$LOG"
