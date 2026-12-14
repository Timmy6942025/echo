#!/bin/sh
# Run a built variant on all four corpora with RT priority + core pinning.
# Usage: ./run.sh VARNAME
set -e
cd "$(dirname "$0")"
DATA=/home/timmy/echo
V=$1
for f in telemetry.txt tele2.txt text.txt binary.bin; do
  sudo -n chrt -f 50 taskset -c 3 ./$V $DATA/$f
done
