#!/bin/bash
# Usage: ./build.sh SRC OUT
set -e
D=/home/timmy/echo/swarm/s16
CC=${CC:-gcc}
CFLAGS="-O3 -march=native -funroll-loops -flto -std=c11 -Wall -Wextra"
$CC $CFLAGS -I$D -o "$2" "$D/bench.c" "$1" -lm
