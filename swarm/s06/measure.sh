#!/bin/bash
# Deterministic instruction-count measurement via callgrind + wall-clock MB/s via dual.
set -e
cd /home/timmy/echo/swarm/s06
DATA=/home/timmy/echo
FILES="telemetry.txt tele2.txt text.txt binary.bin"

cc -O3 -std=gnu11 -Wall -Wextra -Wno-unused-parameter -mtune=cortex-a72 \
   -DFLZ_error=base_error -DFLZ_stats=base_stats -DFLZ_defaults=base_defaults \
   -DFLZ_compressBound=base_compressBound -DFLZ_compress=base_compress \
   -DFLZ_decompress=base_decompress -Ibase -c base/fastlz.c -o base_renamed.o
cc -O3 -std=gnu11 -Wall -Wextra -Wno-unused-parameter -mtune=cortex-a72 -c fastlz.c -o fastlz.o
cc -O3 -std=gnu11 -Ibase onecomp.c fastlz.o base_renamed.o -o onecomp
cc -O3 -std=gnu11 -Wall -Wextra -mtune=cortex-a72 -Ibase dual.c fastlz.o base_renamed.o -o dual

echo "=== callgrind instruction counts (deterministic, compress only incl. tiny startup) ==="
printf "%-14s %10s %14s %14s %9s %8s %8s\n" file bytes base_instr opt_instr speedup base_sz opt_sz
for f in $FILES; do
  cb=$(valgrind --tool=callgrind --callgrind-out-file=/tmp/cgb.out ./onecomp $DATA/$f base 2>/dev/null)
  co=$(valgrind --tool=callgrind --callgrind-out-file=/tmp/cgo.out ./onecomp $DATA/$f opt 2>/dev/null)
  ib=$(grep -m1 '^summary:' /tmp/cgb.out | awk '{print $2}')
  io=$(grep -m1 '^summary:' /tmp/cgo.out | awk '{print $2}')
  n=$(stat -c%s $DATA/$f)
  sp=$(awk -v a=$ib -v b=$io 'BEGIN{printf "%.4f", a/b}')
  printf "%-14s %10s %14s %14s %9s %8s %8s\n" "$f" "$n" "$ib" "$io" "$sp" "$cb" "$co"
done

echo ""
echo "=== wall-clock encode MB/s (paired A/B, noisy under load) ==="
cd $DATA
/home/timmy/echo/swarm/s06/dual -i 15 -b 8 $FILES
