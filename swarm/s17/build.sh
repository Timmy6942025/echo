#!/bin/bash
# Build benchmark binaries. Usage: ./build.sh
set -e
cd "$(dirname "$0")"
CC=gcc
CFLAGS="-O3 -march=native -funroll-loops -std=gnu11 -Wall -Wextra"
# production (Makefile) defines for fb.c
FBDEF="-DORDER=3 -DHASHBITS=12 -DSEED=2 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=44"

$CC $CFLAGS $FBDEF -c fb_base.c -o fb_base.o
$CC $CFLAGS -c bench.c -o bench.o
$CC $CFLAGS -o bench_base bench.o fb_base.o

echo "built bench_base"
