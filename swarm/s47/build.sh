#!/bin/bash
# Build six clang variants of the Echo CLI from an isolated source snapshot.
# Only the optimization flag varies; all other flags are held constant.
set -euo pipefail
cd "$(dirname "$0")"

CC="${CC:-clang-18}"
COMMON="-std=c11 -march=native -funroll-loops -Wall -Wextra"
FB_DEFS="-DORDER=3 -DHASHBITS=12 -DSEED=2 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=44"

# build name : exact extra flags
#   O0     -O0
#   O2     -O2
#   O3     -O3
#   Os     -Os
#   Ofast  -Ofast              (clang: -O3 plus fast-math)
#   ffast  -O2 -ffast-math     (isolates fast-math at a fixed -O2 level)
for spec in "O0:-O0" "O2:-O2" "O3:-O3" "Os:-Os" "Ofast:-Ofast" "ffast:-O2 -ffast-math"; do
  name="${spec%%:*}"
  opt="${spec#*:}"
  odir="build_$name"
  if [[ -x "echo_$name" && "echo_$name" -nt cli.c && "echo_$name" -nt echo.c && "echo_$name" -nt fb.c ]]; then
    echo "skip echo_$name (already built)"
    continue
  fi
  mkdir -p "$odir"
  objs=""
  for f in echo proto session numeric fastlz plz cli; do
    $CC $opt $COMMON -I. -c -o "$odir/$f.o" "$f.c"
    objs="$objs $odir/$f.o"
  done
  $CC $opt $COMMON $FB_DEFS -c -o "$odir/fb.o" fb.c
  objs="$objs $odir/fb.o"
  $CC $opt $COMMON -o "echo_$name" $objs -lm -lpthread
  echo "built echo_$name  ($CC $opt $COMMON)"
done
