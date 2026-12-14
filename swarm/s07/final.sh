#!/bin/bash
# Final verification: paired 3-repeat-median benchmark (2 suites) + fuzz + patch.
set -e
D=/home/timmy/echo/swarm/s07
E=/home/timmy/echo
CFLAGS="-O3 -std=gnu11 -Wall -Wextra -Wno-unused-parameter -mtune=cortex-a72"
mkdir -p "$D/build" "$D/out/final1" "$D/out/final2"
gcc $CFLAGS -I"$D/build/baseinc" -c "$D/build/baseinc/fastlz.c" -o "$D/build/base.raw.o"
gcc $CFLAGS -I"$D" -c "$D/fastlz.c" -o "$D/build/opt.raw.o"
SYMS="FLZ_compress FLZ_compressBound FLZ_decompress FLZ_defaults FLZ_error FLZ_stats"
A=""; B=""
for s in $SYMS; do A="$A --redefine-sym $s=b_$s"; B="$B --redefine-sym $s=o_$s"; done
objcopy $A "$D/build/base.raw.o" "$D/build/base.o"
objcopy $B "$D/build/opt.raw.o" "$D/build/opt.o"
gcc $CFLAGS "$D/bench2.c" "$D/build/base.o" "$D/build/opt.o" -o "$D/build/bench2"
gcc $CFLAGS "$D/fuzz.c" "$D/build/base.o" "$D/build/opt.o" -o "$D/build/fuzz"
F="$E/telemetry.txt $E/tele2.txt $E/logs.txt $E/json.txt $E/csv.txt $E/text.txt $E/source.txt $E/english.txt $E/binary.bin $E/random.bin"
for tag in final1 final2; do
  taskset -c 1 "$D/build/bench2" 8 "$D/out/$tag" $F > "$D/out/$tag/paired.txt"
done
taskset -c 1 "$D/build/fuzz" 200 > "$D/out/fuzz.txt" 2>&1
diff -u "$D/base/fastlz.c" "$D/fastlz.c" > "$D/patch.diff" || true
{ python3 "$D/analyze.py" "$D/out/final1/paired.txt";
  echo "=== final2 ===";
  python3 "$D/analyze.py" "$D/out/final2/paired.txt";
  cat "$D/out/fuzz.txt";
  echo "=== patch lines ==="; wc -l "$D/patch.diff"; } > "$D/out/final_summary.txt"
echo DONE
