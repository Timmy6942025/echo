#!/bin/bash
# Final build + benchmark + verification. Writes everything under out/final/.
set -e
cd /home/timmy/echo/swarm/s15
D=/home/timmy/echo/swarm/s15
E=/home/timmy/echo
mkdir -p "$D/out/final" "$D/build"
CFLAGS="-O3 -march=native -funroll-loops -std=gnu11 -Wall -Wextra -Wno-unused-parameter"
RENAME="-DFLZ_compress=base_compress -DFLZ_defaults=base_defaults -DFLZ_decompress=base_decompress -DFLZ_compressBound=base_compressBound -DFLZ_error=base_error -DFLZ_stats=base_stats"

echo "BUILD START $(date)" > "$D/out/final/status.txt"
gcc $CFLAGS -c $RENAME base/fastlz.c -o build/base_nolto.o
gcc $CFLAGS -c fastlz.c -o build/opt_nolto.o
gcc $CFLAGS bench_pair.c build/base_nolto.o build/opt_nolto.o -o build/bench_pair_nolto
gcc -O3 -march=native -funroll-loops -std=gnu11 -DFLZ_STATS prof.c build/opt_nolto.o -o build/prof
echo "BUILD DONE $(date)" >> "$D/out/final/status.txt"

F="$E/telemetry.txt $E/tele2.txt $E/logs.txt $E/json.txt $E/csv.txt $E/text.txt $E/source.txt $E/english.txt $E/binary.bin $E/random.bin"

# Paired A/B: byte-exact output + roundtrip checks included in tool.
for prof in lz lzs; do
  taskset -c 2 "$D/build/bench_pair_nolto" "$prof" 25 $F \
    > "$D/out/final/pair_$prof.txt" 2>&1
  echo "DONE pair $prof $(date)" >> "$D/out/final/status.txt"
done

# Probe counts (FLZ_STATS to stderr).
"$D/build/prof" lz $F > "$D/out/final/prof_counts.txt" 2>&1
echo "DONE prof $(date)" >> "$D/out/final/status.txt"

# Patch for the parent session.
diff -u base/fastlz.c fastlz.c > "$D/fastlz_matchlen.patch" || true
echo "ALL DONE $(date)" >> "$D/out/final/status.txt"
