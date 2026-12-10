#!/bin/bash
# Encode the same 5 corpora with every build, then hash + compare outputs.
set -u
ROOT=/home/timmy/echo
D=$ROOT/research/portability
BUILDS="gcc-O0 gcc-O2 gcc-O3 gcc-O3-native gcc-Os clang-O2 clang-O3-native gcc-O2-fastmath"
CORPORA="english.txt source.txt json.txt num_walk_pm1.bin random.bin"
PROFILES="max fast lite numeric raw auto"
cd "$ROOT" || exit 1
mkdir -p "$D/enc" "$D/logs" "$D/dec"
: > "$D/logs/enc.log"

for b in $BUILDS; do
    mkdir -p "$D/enc/$b"
    for c in $CORPORA; do
        for p in $PROFILES; do
            out="$D/enc/$b/$c.$p.echo"
            "$D/bin/echo-$b" enc "$c" "$out" "$p" >>"$D/logs/enc.log" 2>&1
            echo "ENC $b $c $p rc=$? size=$(wc -c < "$out")"
        done
    done
done > "$D/logs/encode-progress.log"

echo "ENCODE MATRIX DONE" | tee -a "$D/logs/encode-progress.log"
