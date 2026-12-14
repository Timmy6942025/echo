#!/bin/sh
# Refinement sweep: larger hash tables for digit-quantized order-5.
set -e
cd "$(dirname "$0")"
CC=${CC:-gcc}
CFLAGS="-O3 -march=native -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra"
build() {
  name=$1; shift
  $CC $CFLAGS "$@" -c fb.c -o "$name.o"
  $CC $CFLAGS "$@" bench.c "$name.o" -o "$name"
}
COMMON="-DORDER=5 -DCTXCLASS=1 -DSEED=1 -DRECIP=1 -DSCANV=1 -DLAST=1"

build o5q_h14s1 -DHASHBITS=14 -DMAXTOT=8192 $COMMON -DCFG_ID=80
build o5q_h15s1 -DHASHBITS=15 -DMAXTOT=8192 $COMMON -DCFG_ID=81
build o5q_h13s1t16 -DHASHBITS=13 -DMAXTOT=16384 $COMMON -DCFG_ID=82
build o5q_h14s1t16 -DHASHBITS=14 -DMAXTOT=16384 $COMMON -DCFG_ID=83
build o5q_h15s1t16 -DHASHBITS=15 -DMAXTOT=16384 $COMMON -DCFG_ID=84
build o5q_h14s2 -DHASHBITS=14 -DSEED=2 -DMAXTOT=8192 -DORDER=5 -DCTXCLASS=1 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=85
echo "built refinement variants"
