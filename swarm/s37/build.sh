#!/bin/sh
# Order-5 byte coder variant sweep.  Core fb.c is never touched.
set -e
cd "$(dirname "$0")"
CC=${CC:-gcc}
CFLAGS="-O3 -march=native -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra"
build() {
  name=$1; shift
  $CC $CFLAGS "$@" -c fb.c -o "$name.o"
  $CC $CFLAGS "$@" bench.c "$name.o" -o "$name"
}
COMMON="-DRECIP=1 -DSCANV=1 -DLAST=1"

build o5_h10s2 -DORDER=5 -DHASHBITS=10 -DSEED=2 -DMAXTOT=8192 $COMMON -DCFG_ID=60
build o5_h12s2 -DORDER=5 -DHASHBITS=12 -DSEED=2 -DMAXTOT=8192 $COMMON -DCFG_ID=61
build o5_h13s2 -DORDER=5 -DHASHBITS=13 -DSEED=2 -DMAXTOT=8192 $COMMON -DCFG_ID=62
build o5_h14s2 -DORDER=5 -DHASHBITS=14 -DSEED=2 -DMAXTOT=8192 $COMMON -DCFG_ID=63
build o5_h12s1 -DORDER=5 -DHASHBITS=12 -DSEED=1 -DMAXTOT=8192 $COMMON -DCFG_ID=64
build o5_h13s1 -DORDER=5 -DHASHBITS=13 -DSEED=1 -DMAXTOT=8192 $COMMON -DCFG_ID=65
build o5_h12s2t4 -DORDER=5 -DHASHBITS=12 -DSEED=2 -DMAXTOT=4096 $COMMON -DCFG_ID=66
build o4_h12s2 -DORDER=4 -DHASHBITS=12 -DSEED=2 -DMAXTOT=8192 $COMMON -DCFG_ID=67
echo "built all variants"
