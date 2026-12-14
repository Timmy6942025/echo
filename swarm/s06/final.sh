#!/bin/bash
# Final verification + measurement. Writes results to final-results.txt.
set -e
cd /home/timmy/echo/swarm/s06
DATA=/home/timmy/echo
FILES="telemetry.txt tele2.txt text.txt binary.bin"

{ 
echo "=== BUILD ==="
cc -O3 -std=gnu11 -Wall -Wextra -Wno-unused-parameter -mtune=cortex-a72 \
   -DFLZ_error=base_error -DFLZ_stats=base_stats -DFLZ_defaults=base_defaults \
   -DFLZ_compressBound=base_compressBound -DFLZ_compress=base_compress \
   -DFLZ_decompress=base_decompress -Ibase -c base/fastlz.c -o base_renamed.o
cc -O3 -std=gnu11 -Wall -Wextra -Wno-unused-parameter -mtune=cortex-a72 -c fastlz.c -o fastlz.o
cc -O3 -std=gnu11 -Ibase onecomp.c fastlz.o base_renamed.o -o onecomp
cc -O3 -std=gnu11 -Wall -Wextra -mtune=cortex-a72 -Ibase dual.c fastlz.o base_renamed.o -o dual
cc -O3 -std=gnu11 -Wall -Wextra -Wno-unused-parameter -mtune=cortex-a72 bench.c fastlz.o -o bench_opt
echo "build OK"

echo ""
echo "=== BYTE-EXACT OUTPUT CHECK (baseline vs optimized compressed bytes) ==="
cd $DATA
for f in $FILES; do
    timeout 120 env OUTDIR=/home/timmy/echo/swarm/s06/O_OUT /home/timmy/echo/swarm/s06/bench_opt -i 1 -o opt $f >/dev/null
done
cd /home/timmy/echo/swarm/s06
for f in $FILES; do
    b=B_OUT/base_$f.enc; o=O_OUT/opt_$f.enc
    printf "%-14s size base=%8s opt=%8s  " "$f" "$(stat -c%s $b)" "$(stat -c%s $o)"
    if cmp -s $b $o; then echo "BYTE-IDENTICAL"; else echo "DIFFER!"; fi
done

echo ""
echo "=== CALLGRIND INSTRUCTION COUNTS (deterministic) ==="
printf "%-14s %14s %14s %9s\n" file base_instr opt_instr speedup
for f in $FILES; do
    valgrind --tool=callgrind --callgrind-out-file=/tmp/fb.out ./onecomp $DATA/$f base >/dev/null 2>/dev/null
    valgrind --tool=callgrind --callgrind-out-file=/tmp/fo.out ./onecomp $DATA/$f opt  >/dev/null 2>/dev/null
    ib=$(grep -m1 '^summary:' /tmp/fb.out | awk '{print $2}')
    io=$(grep -m1 '^summary:' /tmp/fo.out | awk '{print $2}')
    awk -v f=$f -v a=$ib -v b=$io 'BEGIN{printf "%-14s %14d %14d %8.4fx\n",f,a,b,a/b}'
done

echo ""
echo "=== WALL-CLOCK ENCODE MB/s (paired A/B, load-noisy) ==="
cd $DATA
/home/timmy/echo/swarm/s06/dual -i 11 -b 6 $FILES
} > /home/timmy/echo/swarm/s06/final-results.txt 2>&1
echo "DONE" >> /home/timmy/echo/swarm/s06/final-results.txt
