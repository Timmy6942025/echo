#!/bin/bash
# Usage: ./bldab.sh <fb_A.c> <fb_B.c> <binary> [extra defines for B...]
set -e
cd "$(dirname "$0")"
A="$1"; B="$2"; OUT="$3"; shift 3
EXTRA="$*"
CC=gcc
CFLAGS="-O3 -march=native -funroll-loops -std=gnu11 -w"
FBDEF="-DORDER=3 -DHASHBITS=12 -DSEED=2 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=44"
RNAME="-Dfb_encode=fb_encode_A -Dfb_decode=fb_decode_A -Dfb_config_name=fb_config_name_A"
RNBME="-Dfb_encode=fb_encode_B -Dfb_decode=fb_decode_B -Dfb_config_name=fb_config_name_B"
$CC $CFLAGS $FBDEF $RNAME -c "$A" -o _a.o
$CC $CFLAGS $FBDEF $RNBME $EXTRA -c "$B" -o _b.o
$CC $CFLAGS -c bench_ab.c -o _ab.o
$CC $CFLAGS -o "$OUT" _ab.o _a.o _b.o
