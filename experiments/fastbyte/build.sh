#!/bin/sh
# Build all coder configurations. Usage: ./build.sh
set -e
cd "$(dirname "$0")"
CC=${CC:-gcc}
CFLAGS="-O3 -march=native -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra"
build() {
  name=$1; shift
  $CC $CFLAGS "$@" -c fb.c -o "$name.o"
  $CC $CFLAGS "$@" bench.c "$name.o" -o "$name"
}
build fb_o0      -DORDER=0 -DCFG_ID=0 -DSEED=0
build fb_o1      -DORDER=1 -DCFG_ID=1 -DSEED=0
build fb_o2      -DORDER=2 -DHASHBITS=12 -DCFG_ID=2 -DSEED=0
build fb_o2seed  -DORDER=2 -DHASHBITS=12 -DCFG_ID=2
build fb_o2s4    -DORDER=2 -DHASHBITS=12 -DMAXTOT=4096 -DCFG_ID=5
build fb_o2s9    -DORDER=2 -DHASHBITS=9 -DCFG_ID=7
build fb_o2s14   -DORDER=2 -DHASHBITS=14 -DCFG_ID=8
build fb_o3seed  -DORDER=3 -DHASHBITS=13 -DCFG_ID=4
build fb_o3s14   -DORDER=3 -DHASHBITS=14 -DCFG_ID=9
build fb_o2rec   -DORDER=2 -DHASHBITS=12 -DRECIP=1 -DCFG_ID=3
