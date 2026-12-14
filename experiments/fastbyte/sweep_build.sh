#!/bin/sh
# Build a sweep of compression configurations.
set -e
cd "$(dirname "$0")"
CC=${CC:-gcc}
CFLAGS="-O3 -march=native -std=c11 -D_POSIX_C_SOURCE=200809L"
build() {
  name=$1; shift
  $CC $CFLAGS "$@" -c fb.c -o "$name.o"
  $CC $CFLAGS "$@" bench.c "$name.o" -o "$name"
}
build sw_o3h13   -DORDER=3 -DHASHBITS=13 -DCFG_ID=10
build sw_o3h15   -DORDER=3 -DHASHBITS=15 -DCFG_ID=11
build sw_o3h13s  -DORDER=3 -DHASHBITS=13 -DMAXTOT=4096 -DCFG_ID=12
build sw_o3h13x  -DORDER=3 -DHASHBITS=13 -DXFORM=1 -DCFG_ID=13
build sw_o3h15x  -DORDER=3 -DHASHBITS=15 -DXFORM=1 -DCFG_ID=14
build sw_o2h12x  -DORDER=2 -DHASHBITS=12 -DXFORM=1 -DCFG_ID=15
build sw_o2h12xt -DORDER=2 -DHASHBITS=12 -DMAXTOT=4096 -DXFORM=1 -DCFG_ID=16
build sw_o3h13xor -DORDER=3 -DHASHBITS=13 -DXFORM=2 -DCFG_ID=17
