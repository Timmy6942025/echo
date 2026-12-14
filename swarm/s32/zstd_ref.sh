#!/bin/sh
# s32: zstd -1 reference sizes on all corpora (raw frame bytes, no checksum).
cd /home/timmy/echo
for f in telemetry.txt tele2.txt logs.txt json.txt csv.txt text.txt source.txt english.txt binary.bin random.bin; do
  sz=$(zstd -q -1 -f -c "$f" | wc -c)
  raw=$(wc -c < "$f")
  printf '%-16s %9s %9s\n' "$f" "$raw" "$sz"
done
