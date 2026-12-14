#!/bin/bash
# Usage: ./bldab3.sh <candidate.c> <out> [extra defines]
set -e
cd "$(dirname "$0")"
CAND="$1"; OUT="$2"; shift 2
EXTRA="$*"
CC=gcc
CFLAGS="-O3 -march=native -funroll-loops -std=gnu11 -w"
FBDEF="-DORDER=3 -DHASHBITS=12 -DSEED=2 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=44"
$CC $CFLAGS $FBDEF -Dfb_encode=fb_encode_A -Dfb_decode=fb_decode_A -Dfb_config_name=fb_config_name_A -c fb_base.c -o _a.o
$CC $CFLAGS $FBDEF -Dfb_encode=fb_encode_B -Dfb_decode=fb_decode_B -Dfb_config_name=fb_config_name_B -c fb_base.c -o _b.o
$CC $CFLAGS $FBDEF -Dfb_encode=fb_encode_C -Dfb_decode=fb_decode_C -Dfb_config_name=fb_config_name_C $EXTRA -c "$CAND" -o _c.o
$CC $CFLAGS -c bench_ab3.c -o _ab3.o
$CC $CFLAGS -o "$OUT" _ab3.o _a.o _b.o _c.o
