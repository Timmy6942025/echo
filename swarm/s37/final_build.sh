#!/bin/sh
# Final build: order-5 variants, the current core byte-coder baseline, and the
# in-process zstd -1 reference.  Core files are not modified.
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

build base_o3   -DORDER=3 -DHASHBITS=12 -DSEED=2 -DMAXTOT=8192 $COMMON -DCFG_ID=44
build o5_h10s2  -DORDER=5 -DHASHBITS=10 -DSEED=2 -DMAXTOT=8192 $COMMON -DCFG_ID=60
build o5q_h12s1 -DORDER=5 -DCTXCLASS=1 -DHASHBITS=12 -DSEED=1 -DMAXTOT=8192 $COMMON -DCFG_ID=71
build o5q_h13s1t16 -DORDER=5 -DCTXCLASS=1 -DHASHBITS=13 -DSEED=1 -DMAXTOT=16384 $COMMON -DCFG_ID=82
build o5q_h14s2 -DORDER=5 -DCTXCLASS=1 -DHASHBITS=14 -DSEED=2 -DMAXTOT=8192 $COMMON -DCFG_ID=85
build o5q_h15s1 -DORDER=5 -DCTXCLASS=1 -DHASHBITS=15 -DSEED=1 -DMAXTOT=8192 $COMMON -DCFG_ID=81

$CC $CFLAGS -o zstdbench zstdbench.c -l:libzstd.so.1
echo "built final variants + zstdbench"
