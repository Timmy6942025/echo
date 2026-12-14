#!/bin/sh
set -e
cd /home/timmy/echo/swarm/s26
CC=gcc
CF="-O3 -mcpu=cortex-a72 -std=c11 -D_POSIX_C_SOURCE=200809L"
build() {
  name=$1; shift
  $CC $CF "$@" -c hybrid.c -o "$name.o"
  $CC $CF bench_hz.c "$name.o" -o "$name"
}
build hz_o0 -DHZ_ORDER=0 -DHZ_CFG_ID=10
build hz_o1 -DHZ_ORDER=1 -DHZ_CFG_ID=11
build hz_o2 -DHZ_ORDER=2 -DHZ_HASHBITS=12 -DHZ_SEED=1 -DHZ_CFG_ID=12
build hz_o3 -DHZ_ORDER=3 -DHZ_HASHBITS=12 -DHZ_SEED=1 -DHZ_CFG_ID=13
echo BUILD_ALL_DONE
