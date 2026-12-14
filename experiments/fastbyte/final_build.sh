#!/bin/sh
# Build the final family of byte-level range-coder variants.
set -e
cd "$(dirname "$0")"
CC=${CC:-gcc}
CFLAGS="-O3 -mcpu=cortex-a72 -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra"
build() {
  name=$1; shift
  $CC $CFLAGS "$@" -c fb.c -o "$name.o"
  $CC $CFLAGS "$@" bench.c "$name.o" -o "$name"
}
build f_o0    -DORDER=0 -DSEED=0 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=40
build f_o1    -DORDER=1 -DSEED=0 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=41
build f_o2    -DORDER=2 -DHASHBITS=12 -DSEED=2 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=42
build f_o2s1  -DORDER=2 -DHASHBITS=12 -DSEED=1 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=43
build f_o3    -DORDER=3 -DHASHBITS=12 -DSEED=2 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=44
build f_o3s1  -DORDER=3 -DHASHBITS=12 -DSEED=1 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=45
build f_o3h13 -DORDER=3 -DHASHBITS=13 -DSEED=2 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=46
