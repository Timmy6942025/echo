#!/bin/bash
# Full A/B benchmark sweep. A=baseline fb_base.c, B=candidate.
cd /home/timmy/echo/swarm/s17
LOG=bench_results.txt
: > "$LOG"
echo "START $(date) load=$(cut -d' ' -f1-3 /proc/loadavg)" >> "$LOG"

build() { # A B out [extra]
    ./bldab.sh "$1" "$2" "$3" ${4:-} >> "$LOG" 2>&1
    echo "BUILT $3 $(date +%T)" >> "$LOG"
}
run() { # binary file reps
    echo "RUN $1 $2 reps=$3 $(date +%T)" >> "$LOG"
    timeout 120 taskset -c 0 "./$1" "/home/timmy/echo/$2" "$3" >> "$LOG" 2>&1
    echo "DONE $1 $2 rc=$? $(date +%T)" >> "$LOG"
}

build fb_base.c fb_base.c ab_sanity
build fb_base.c fb_opt.c ab_opt
build fb_base.c fb_opt.c ab_opt_sk -DSHIFTK=1

for round in 1 2; do
  echo "=== ROUND $round ===" >> "$LOG"
  run ab_sanity telemetry.txt 9
  run ab_opt    telemetry.txt 9
  run ab_opt_sk telemetry.txt 9
  run ab_sanity tele2.txt 9
  run ab_opt    tele2.txt 9
  run ab_opt_sk tele2.txt 9
  run ab_sanity binary.bin 5
  run ab_opt    binary.bin 5
  run ab_opt_sk binary.bin 5
done
echo "END $(date)" >> "$LOG"
