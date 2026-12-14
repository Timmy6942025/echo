#!/bin/bash
# Build four optimization variants of the Echo CLI from an isolated source copy.
# Only -O level varies; all other flags are held constant across builds.
set -euo pipefail
cd "$(dirname "$0")"
SRC=src
COMMON="-std=c11 -march=native -funroll-loops -flto -Wall -Wextra"
FB_DEFS="-DORDER=3 -DHASHBITS=12 -DSEED=2 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=44"

for OPT in O0 O2 O3 Ofast; do
  ODIR="build_$OPT"
  mkdir -p "$ODIR"
  FLAGS="-$OPT $COMMON"
  OBJS=""
  for f in echo proto session numeric fastlz plz cli; do
    gcc $FLAGS -I"$SRC" -c -o "$ODIR/$f.o" "$SRC/$f.c"
    OBJS="$OBJS $ODIR/$f.o"
  done
  gcc $FLAGS -I"$SRC" $FB_DEFS -c -o "$ODIR/fb.o" "$SRC/fb.c"
  OBJS="$OBJS $ODIR/fb.o"
  gcc $FLAGS -o "echo_$OPT" $OBJS -lm -lpthread
  echo "built echo_$OPT"
done
