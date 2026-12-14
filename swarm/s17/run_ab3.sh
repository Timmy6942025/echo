#!/bin/bash
cd /home/timmy/echo/swarm/s17
LOG=bench_ab3_results.txt
: > "$LOG"
echo "START $(date) load=$(cut -d' ' -f1-3 /proc/loadavg)" >> "$LOG"

bash ./bldab3.sh fb_base.c ab3_sanity >> "$LOG" 2>&1
bash ./bldab3.sh fb_opt.c  ab3_opt >> "$LOG" 2>&1
bash ./bldab3.sh fb_opt.c  ab3_opt_sk -DSHIFTK=1 >> "$LOG" 2>&1
bash ./bldab3.sh fb_opt.c  ab3_opt_nopf -DPF=0 -DSHIFTK=1 >> "$LOG" 2>&1
echo BUILT >> "$LOG"

run() { echo "RUN $1 $2 reps=$3 $(date +%T)" >> "$LOG";
        timeout 110 taskset -c 0 "./$1" "/home/timmy/echo/$2" "$3" >> "$LOG" 2>&1; }
for b in ab3_sanity ab3_opt ab3_opt_sk ab3_opt_nopf; do
  run $b telemetry.txt 9
  run $b tele2.txt 9
  run $b binary.bin 5
done
echo "END $(date)" >> "$LOG"
