#!/bin/sh
# Order-5 with digit-quantized context history (CTXCLASS=1).
set -e
cd "$(dirname "$0")"
CC=${CC:-gcc}
CFLAGS="-O3 -march=native -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra"
build() {
  name=$1; shift
  $CC $CFLAGS "$@" -c fb.c -o "$name.o"
  $CC $CFLAGS "$@" bench.c "$name.o" -o "$name"
}
COMMON="-DORDER=5 -DCTXCLASS=1 -DRECIP=1 -DSCANV=1 -DLAST=1"

build o5q_h10s1 -DHASHBITS=10 -DSEED=1 -DMAXTOT=8192 $COMMON -DCFG_ID=70
build o5q_h12s1 -DHASHBITS=12 -DSEED=1 -DMAXTOT=8192 $COMMON -DCFG_ID=71
build o5q_h12s2 -DHASHBITS=12 -DSEED=2 -DMAXTOT=8192 $COMMON -DCFG_ID=72
build o5q_h13s1 -DHASHBITS=13 -DSEED=1 -DMAXTOT=8192 $COMMON -DCFG_ID=73
build o5q_h12s1t4 -DHASHBITS=12 -DSEED=1 -DMAXTOT=4096 $COMMON -DCFG_ID=74
build o5q_h12s1t2 -DHASHBITS=12 -DSEED=1 -DMAXTOT=2048 $COMMON -DCFG_ID=75
build o5q_h12s0 -DHASHBITS=12 -DSEED=0 -DMAXTOT=2048 $COMMON -DCFG_ID=76
echo "built quantized variants"
