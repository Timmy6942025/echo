#!/bin/bash
# Decode a frame produced by build A with build B: cross-build format check.
set -u
ROOT=/home/timmy/echo
D=$ROOT/research/portability
BUILDS="gcc-O0 gcc-O2 gcc-O3 gcc-O3-native gcc-Os clang-O2 clang-O3-native gcc-O2-fastmath"
CORPORA="english.txt source.txt json.txt num_walk_pm1.bin random.bin"
PROFILES="max fast lite numeric raw auto"
cd "$ROOT" || exit 1
mkdir -p "$D/logs"
: > "$D/logs/crossdecode.log"
pass=0; fail=0
check() {
    enc_build=$1; dec_build=$2; c=$3; p=$4
    src="$D/enc/$enc_build/$c.$p.echo"
    out="$D/logs/xdec.tmp"
    "$D/bin/echo-$dec_build" dec "$src" "$out" >>"$D/logs/crossdecode.log" 2>&1
    rc=$?
    if [ $rc -eq 0 ] && cmp -s "$out" "$c"; then
        pass=$((pass+1))
    else
        fail=$((fail+1))
        echo "FAIL enc=$enc_build dec=$dec_build corpus=$c profile=$p rc=$rc" >>"$D/logs/crossdecode.log"
    fi
}
# Every decoder reads frames written by the gcc-O2 reference encoder.
for d in $BUILDS; do
    for c in $CORPORA; do
        for p in $PROFILES; do
            check gcc-O2 "$d" "$c" "$p"
        done
    done
done
# Reverse direction: non-reference encoders -> gcc-O0 / gcc-O3-native decoders.
for e in clang-O3-native gcc-O2-fastmath gcc-O0; do
    for d in gcc-O0 gcc-O3-native; do
        for c in $CORPORA; do
            for p in max numeric auto; do
                check "$e" "$d" "$c" "$p"
            done
        done
    done
done
echo "CROSS-DECODE pass=$pass fail=$fail" | tee -a "$D/logs/crossdecode-summary.txt"
