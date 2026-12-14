#!/bin/bash
cd /home/timmy/echo/experiments/binary/lab || exit 1
name=$1; shift
gcc -O3 -march=native -std=c11 -Wall -Wextra \
  -DECHO_POS_BITS=3 -DECHO_APM1_POS=1 -DECHO_MIX_SHIFT=11 \
  -DECHO_ECOUNT_LIMIT=16 -DECHO_EXTRA_MODELS=1 "$@" \
  -o ../echo_$name lab.c cli.c proto.c session.c numeric.c -lm || exit 1
cd ..
printf '%-14s ' "$name"
python3 bench.py ./echo_$name $name max | awk '{printf "%s=%s ", $2,$3}'
echo
