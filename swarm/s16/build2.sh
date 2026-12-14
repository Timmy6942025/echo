#!/bin/bash
# Usage: ./build2.sh OPT_SRC OUT
set -e
D=/home/timmy/echo/swarm/s16
CC=${CC:-gcc}
RENAME="-DFLZ_compress=base_compress -DFLZ_decompress=base_decompress -DFLZ_defaults=base_defaults -DFLZ_compressBound=base_compressBound -DFLZ_error=base_error -DFLZ_stats=base_stats"
CFLAGS="-O3 -march=native -funroll-loops -flto -std=c11 -Wall -Wextra"
$CC $CFLAGS -I$D -D_POSIX_C_SOURCE=200809L -c $RENAME -o $D/_base2.o $D/base.c
$CC $CFLAGS -I$D -D_POSIX_C_SOURCE=200809L -c -o $D/_opt2.o "$1"
$CC $CFLAGS -I$D -o "$2" $D/bench2.c $D/_base2.o $D/_opt2.o -lm
