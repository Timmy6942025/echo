#!/bin/bash
# Usage: ./bld.sh <fb_source.c> <binary> [extra defines...]
set -e
cd "$(dirname "$0")"
SRC="$1"; OUT="$2"; shift 2
EXTRA="$*"
CC=gcc
CFLAGS="-O3 -march=native -funroll-loops -std=gnu11 -w"
FBDEF="-DORDER=3 -DHASHBITS=12 -DSEED=2 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=44"
$CC $CFLAGS $FBDEF $EXTRA -c "$SRC" -o _fb.o
$CC $CFLAGS -c bench2.c -o _bench.o
$CC $CFLAGS -o "$OUT" _bench.o _fb.o
