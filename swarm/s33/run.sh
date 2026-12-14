#!/bin/sh
# Reproduce the whole sweep.  Safe to re-run: completed flag sets are cached in
# sweep_work/state.json and skipped.
cd "$(dirname "$0")"
setsid nohup python3 sweep.py > sweep_stdout.log 2>&1 < /dev/null &
echo "sweep pid $!; progress in sweep.log"
