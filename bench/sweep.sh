#!/bin/bash
# usage: sweep.sh "label" "-DFOO=1 -DBAR=2"
label="$1"; flags="$2"
cc -O3 -std=c11 $flags -o /tmp/echo_sweep src/echo.c src/cli.c -lm 2>/dev/null || { echo "$label BUILD FAIL"; exit 1; }
out=""
for f in tests/data/telemetry.txt tests/data/source.txt tests/data/english.txt tests/data/binary.bin; do
  sz=$(/tmp/echo_sweep enc $f /tmp/sw.out 2>&1 | sed 's/.*enc=\([0-9]*\).*/\1/')
  out="$out $(printf '%s=%s' $(basename "$f" .txt) $sz)"
done
echo "$label$out"
