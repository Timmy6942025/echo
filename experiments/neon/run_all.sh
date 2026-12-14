#!/bin/sh
# Reproduce all numbers in RESULTS.md.  RT scheduling keeps the Pi's other
# load from stealing the pinned core; drop `sudo -n chrt -f 90` if unavailable.
set -e
cd "$(dirname "$0")"
make -s
if sudo -n chrt -f 90 true 2>/dev/null; then
    R="sudo -n chrt -f 90 taskset -c 1"
else
    R="taskset -c 1"
fi
{
  echo "=== CPU ==="
  uname -m
  grep -E '^(processor|Features|CPU part|Model)' /proc/cpuinfo | head -8
  cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq
  echo "=== bench_core telemetry ==="; $R ./bench_core /home/timmy/echo/telemetry.txt
  echo "=== bench_core text ==="; $R ./bench_core /home/timmy/echo/text.txt
  echo "=== bench_core random ==="; $R ./bench_core /home/timmy/echo/random.bin
  echo "=== bench_components telemetry ==="; $R ./bench_components /home/timmy/echo/telemetry.txt
  echo "=== bench_components text ==="; $R ./bench_components /home/timmy/echo/text.txt
  echo "=== bench_neon ==="; $R ./bench_neon
  echo "=== bench_rc4 ==="; $R ./bench_rc4 100000
  echo "=== bench_bytesym ==="; $R ./bench_bytesym 1000000
  echo "=== bench_byterc (invalid carry handling) ==="; $R ./bench_byterc 1000000 || true
  echo "=== bench_rans random ==="; $R ./bench_rans 1000000
  echo "=== bench_rans text ==="; $R ./bench_rans 400000 /home/timmy/echo/text.txt
} 2>&1 | tee runs.log
