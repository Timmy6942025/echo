#!/bin/bash
# ESP/1 framing byte-identity across builds (CRC32C table vs HW path).
set -u
ROOT=/home/timmy/echo
D=$ROOT/research/portability
BUILDS="gcc-O0 gcc-O2 gcc-O3 gcc-O3-native gcc-Os clang-O2 clang-O3-native gcc-O2-fastmath"
cd "$ROOT" || exit 1
mkdir -p "$D/logs/frame"
head -c 8192 english.txt > "$D/corpora_small/english8k.txt"
head -c 8192 num_walk_pm1.bin > "$D/corpora_small/numeric8k.bin"
: > "$D/logs/framing.log"
for c in english8k.txt numeric8k.bin; do
    for mode in compact robust; do
        for b in $BUILDS; do
            f="$D/logs/frame/$c.$mode.$b.bin"
            if [ "$mode" = robust ]; then args="senc 512 robust"; else args="senc 512"; fi
            "$D/bin/echo-$b" $args < "$D/corpora_small/$c" > "$f" 2>>"$D/logs/framing.log"
            echo "FRAME $c $mode $b rc=$? sha=$(sha256sum "$f" | cut -d' ' -f1) size=$(wc -c < "$f")"
        done | tee -a "$D/logs/frame-hashes.txt"
        # decode every build's stream with two independent decoders
        for e in $BUILDS; do
            for d in gcc-O0 clang-O3-native; do
                if [ "$mode" = robust ]; then dargs="sdec robust"; else dargs="sdec"; fi
                "$D/bin/echo-$d" $dargs < "$D/logs/frame/$c.$mode.$e.bin" > "$D/logs/frame/x.tmp" 2>>"$D/logs/framing.log"
                if cmp -s "$D/logs/frame/x.tmp" "$D/corpora_small/$c"; then
                    echo "FRAME-XDEC PASS enc=$e dec=$d $c $mode" >>"$D/logs/frame-xdec.txt"
                else
                    echo "FRAME-XDEC FAIL enc=$e dec=$d $c $mode" >>"$D/logs/frame-xdec.txt"
                fi
            done
        done
    done
done
echo "FRAMING DONE pass=$(grep -c PASS "$D/logs/frame-xdec.txt") fail=$(grep -c FAIL "$D/logs/frame-xdec.txt")"
