#!/bin/bash
# Build baseline + optimized FastLZ, benchmark on all corpora (lz & lzs),
# verify byte-exact compressed outputs and byte-exact round trips.
# Usage: ./run.sh [REPS] [TAG]
set -e
D=/home/timmy/echo/swarm/s15
E=/home/timmy/echo
REPS=${1:-7}
TAG=${2:-run}
CFLAGS="-O3 -march=native -funroll-loops -flto -std=gnu11 -Wall -Wextra -Wno-unused-parameter"
mkdir -p "$D/build" "$D/out/$TAG/base" "$D/out/$TAG/opt"

gcc $CFLAGS -c "$D/base/fastlz.c" -o "$D/build/base.o"
gcc $CFLAGS "$D/bench.c" "$D/build/base.o" -o "$D/build/bench_base"
gcc $CFLAGS -c "$D/fastlz.c"    -o "$D/build/opt.o"
gcc $CFLAGS "$D/bench.c" "$D/build/opt.o"  -o "$D/build/bench_opt"

F="$E/telemetry.txt $E/tele2.txt $E/logs.txt $E/json.txt $E/csv.txt $E/text.txt $E/source.txt $E/english.txt $E/binary.bin $E/random.bin"

for prof in lz lzs; do
  for v in base opt; do
    taskset -c 2 "$D/build/bench_$v" "$prof" "$D/out/$TAG/$v" "$REPS" $F \
      | tee "$D/out/$TAG/$v.$prof.txt"
  done
  echo "--- byte-exact compressed-output comparison ($prof) ---" | tee "$D/out/$TAG/cmp.$prof.txt"
  same=1
  for f in $F; do
    b=$(basename "$f")
    if cmp -s "$D/out/$TAG/base/$b.$prof.flz" "$D/out/$TAG/opt/$b.$prof.flz"; then
      echo "IDENTICAL  $b.$prof" | tee -a "$D/out/$TAG/cmp.$prof.txt"
    else
      echo "DIFFERENT  $b.$prof" | tee -a "$D/out/$TAG/cmp.$prof.txt"
      same=0
    fi
  done
  if [ "$same" -ne 1 ]; then
    echo "ERROR: compressed output differs for profile $prof" >&2
    exit 1
  fi
done
echo "ALL BYTE-EXACT: base and opt compressed streams identical on all corpora."
