#!/bin/bash
# Local zstd determinism control experiment (same input/config => same bytes).
set -u
ROOT=/home/timmy/echo
D=$ROOT/research/portability
cd "$ROOT" || exit 1
mkdir -p "$D/logs/zstd"
: > "$D/logs/zstd/zstd.log"
for c in english.txt source.txt json.txt num_walk_pm1.bin random.bin; do
    for level in 3 19; do
        zstd -q -f -$level -o "$D/logs/zstd/$c.$level.a.zst" "$c" >>"$D/logs/zstd/zstd.log" 2>&1
        zstd -q -f -$level -o "$D/logs/zstd/$c.$level.b.zst" "$c" >>"$D/logs/zstd/zstd.log" 2>&1
        a=$(sha256sum "$D/logs/zstd/$c.$level.a.zst" | cut -d' ' -f1)
        b=$(sha256sum "$D/logs/zstd/$c.$level.b.zst" | cut -d' ' -f1)
        if [ "$a" = "$b" ]; then verdict=IDENTICAL; else verdict=DIFFERENT; fi
        echo "ZSTD $c level=$level $verdict sha256=$a" | tee -a "$D/logs/zstd/determinism.txt"
    done
done
echo "=== zstd version ===" | tee -a "$D/logs/zstd/determinism.txt"
zstd --version | tee -a "$D/logs/zstd/determinism.txt"
