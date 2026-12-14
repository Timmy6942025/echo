#!/bin/sh
# Build byte-coder variants. Usage: ./build.sh
set -e
cd "$(dirname "$0")"
CC=${CC:-gcc}
CFLAGS="-O3 -mcpu=cortex-a72 -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra"
build() {
  name=$1; shift
  $CC $CFLAGS "$@" -c fb_opt.c -o "$name.o"
  $CC $CFLAGS "$@" bench.c "$name.o" -o "$name"
}
# baseline reproduction
build base_o3   -DORDER=3 -DHASHBITS=12 -DSEED=2 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=44
build base_o3s1 -DORDER=3 -DHASHBITS=12 -DSEED=1 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=45
