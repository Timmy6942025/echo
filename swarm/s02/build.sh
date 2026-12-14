#!/bin/sh
# Build fb coder variants for the s02 byte-coder speed experiment.
# The BASE flags reproduce the core Makefile's fb.o build exactly:
#   -O3 -march=native -funroll-loops -flto -std=c11 -Wall -Wextra
#   -DORDER=3 -DHASHBITS=12 -DSEED=2 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=44
set -e
cd "$(dirname "$0")"
CC=${CC:-gcc}
BASE="-O3 -march=native -funroll-loops -flto -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra"
DEF="-DORDER=3 -DHASHBITS=12 -DSEED=2 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=44"

build() {
  name=$1; src=$2; shift 2
  $CC $BASE $DEF "$@" -c "$src" -o "$name.o"
  $CC $BASE $DEF "$@" bench3.c "$name.o" -o "$name" -lm
}

# current baseline, verbatim source
build base fb_base.c

# optimized variants added below by experiment
for src in fb_*.c; do
  case "$src" in fb_base.c|fb_prof.c) continue;; esac
  [ -e "$src" ] || continue
  name=${src%.c}
  build "$name" "$src"
done
