#!/bin/bash
cd /home/timmy/echo/swarm/s17
LOG=final_results.txt
: > "$LOG"
echo "START $(date) load=$(cut -d' ' -f1-3 /proc/loadavg)" >> "$LOG"

# 1. Generate patch (unified diff base -> optimized)
diff -u fb_base.c fb_opt.c > patch.diff || true
echo "PATCH_LINES $(wc -l < patch.diff)" >> "$LOG"

# 2. Build standalone final encoder/decoder benchmark (production flags)
gcc -O3 -march=native -funroll-loops -std=gnu11 -w \
    -DORDER=3 -DHASHBITS=12 -DSEED=2 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=44 \
    -c fb_opt.c -o _fb_final.o
gcc -O3 -march=native -std=gnu11 -w -c bench2.c -o _bench2.o
gcc -O3 -march=native -w -o bench_final _bench2.o _fb_final.o
echo "BUILT $(date +%T)" >> "$LOG"

# 3. Byte-exact round-trip verification on all three corpora
for f in telemetry.txt tele2.txt binary.bin; do
  echo "VERIFY $f" >> "$LOG"
  timeout 110 taskset -c 0 ./bench_final "/home/timmy/echo/$f" >> "$LOG" 2>&1
  echo "rc=$?" >> "$LOG"
done
echo "END $(date)" >> "$LOG"
