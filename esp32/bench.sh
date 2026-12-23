#!/usr/bin/env bash
# Benchmark the MCU profiles on the host (Pi 4B) against the full profile,
# verify enc -> dec -> cmp for every case, and emit a machine-readable TSV.
#
#   ./bench.sh                # builds, encodes/decodes 3 corpora x 4 profiles
#
# The CLI's default `auto` portfolio now includes prism/fwdelta/zf5/aurora
# and other codecs that bypass the MCU predictor tables, so this benchmark
# passes the explicit `max` runtime profile (all models active under the
# compile-time drop mask) to measure the tiny/balanced/max/full predictor
# profiles themselves.  `auto` sizes on master are reported separately in
# RESULTS.md.
#
# CPU time comes from cli.c's CLOCK_PROCESS_CPUTIME_ID measurement
# (ECHO_CPU_TIME=1 -> the `cpu=` field; cli.c's `time=` field is wall time).
# Wall time is measured here with date(1).  Neither is an ESP32 measurement.
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
SRC=$(cd "$HERE/.." && pwd)
BUILD="$HERE/build/bench"
mkdir -p "$BUILD"

"$HERE/build.sh" > "$BUILD/build_output.txt" 2>&1

# Record and later re-check the source hashes the binaries were built from.
(cd "$SRC" && sha256sum src/*.c src/*.h) > "$BUILD/source_hashes.txt"

FILES=(tests/data/telemetry.txt tests/data/tele2.txt tests/data/json.txt)
PROFILES=(tiny balanced max full)
declare -A BIN
BIN[tiny]="$HERE/echo_tiny"
BIN[balanced]="$HERE/echo_mcu"
BIN[max]="$HERE/echo_max"
BIN[full]="$HERE/echo_full"

TSV="$BUILD/bench.tsv"
: > "$TSV"
printf 'profile\tfile\traw\tcomp\tratio\tcpu_s\twall_s\tMBps_cpu\troundtrip\n' >> "$TSV"

declare -A COMP RATIO CPU WALL MBPS RT

field() { grep -oE "$1" "$2" | tail -1 | cut -d= -f2; }

cd "$SRC"   # corpora paths are relative to the echo directory
for p in "${PROFILES[@]}"; do
    for f in "${FILES[@]}"; do
        b=$(basename "$f")
        enc="$BUILD/${p}_${b}.enc"
        dec="$BUILD/${p}_${b}.dec"
        log="$BUILD/${p}_${b}.enc.log"
        dlog="$BUILD/${p}_${b}.dec.log"

        t0=$(date +%s%N)
        ECHO_CPU_TIME=1 "${BIN[$p]}" enc "$f" "$enc" max 2> "$log"
        t1=$(date +%s%N)
        ECHO_CPU_TIME=1 "${BIN[$p]}" dec "$enc" "$dec" 2> "$dlog"
        if cmp -s "$f" "$dec"; then st=PASS; else st=FAIL; fi

        raw=$(field 'in=[0-9]+' "$log")
        comp=$(field 'enc=[0-9]+' "$log")
        ratio=$(field 'ratio=[0-9.]+' "$log")
        cpu=$(grep -oE 'cpu=[0-9.]+s' "$log" | tail -1 | tr -d 's' | cut -d= -f2)
        wall=$(awk -v a="$t0" -v b="$t1" 'BEGIN { printf "%.3f", (b-a)/1e9 }')
        mbps=$(awk -v n="$raw" -v t="$cpu" 'BEGIN { printf "%.3f", (t > 0) ? n/t/1e6 : 0 }')

        COMP["$p|$f"]=$comp
        RATIO["$p|$f"]=$ratio
        CPU["$p|$f"]=$cpu
        WALL["$p|$f"]=$wall
        MBPS["$p|$f"]=$mbps
        RT["$p|$f"]=$st

        printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n' \
            "$p" "$f" "$raw" "$comp" "$ratio" "$cpu" "$wall" "$mbps" "$st" >> "$TSV"
    done
done

printf '\n=== Per-profile encode (host: %s, gcc %s) ===\n' "$(uname -m)" "$(gcc -dumpversion)"
printf '%-9s %-14s %9s %9s %8s %8s %8s %9s %s\n' \
    profile file raw comp ratio cpu_s wall_s MBps_cpu roundtrip
for p in "${PROFILES[@]}"; do
    for f in "${FILES[@]}"; do
        printf '%-9s %-14s %9s %9s %8s %8s %8s %9s %s\n' \
            "$p" "$f" "$(field 'in=[0-9]+' "$BUILD/${p}_$(basename "$f").enc.log")" \
            "${COMP["$p|$f"]}" "${RATIO["$p|$f"]}" "${CPU["$p|$f"]}" \
            "${WALL["$p|$f"]}" "${MBPS["$p|$f"]}" "${RT["$p|$f"]}"
    done
done

printf '\n=== Compressed size vs full profile (bytes; lower is better) ===\n'
printf '%-14s %10s %10s %8s %10s %8s %10s %8s\n' \
    file full tiny vs_full balanced vs_full max vs_full
for f in "${FILES[@]}"; do
    base=${COMP["full|$f"]}
    dt=$(awk -v a="${COMP["tiny|$f"]}" -v b="$base" 'BEGIN{printf "%+.1f%%", 100*(a-b)/b}')
    db=$(awk -v a="${COMP["balanced|$f"]}" -v b="$base" 'BEGIN{printf "%+.1f%%", 100*(a-b)/b}')
    dm=$(awk -v a="${COMP["max|$f"]}" -v b="$base" 'BEGIN{printf "%+.1f%%", 100*(a-b)/b}')
    printf '%-14s %10s %10s %8s %10s %8s %10s %8s\n' \
        "$f" "$base" "${COMP["tiny|$f"]}" "$dt" \
        "${COMP["balanced|$f"]}" "$db" "${COMP["max|$f"]}" "$dm"
done

printf '\n=== Encode CPU seconds vs full profile ===\n'
printf '%-14s %9s %9s %9s %9s\n' file full tiny balanced max
for f in "${FILES[@]}"; do
    printf '%-14s %9s %9s %9s %9s\n' "$f" \
        "${CPU["full|$f"]}" "${CPU["tiny|$f"]}" \
        "${CPU["balanced|$f"]}" "${CPU["max|$f"]}"
done

printf '\n=== Source integrity ===\n'
(cd "$SRC" && sha256sum -c "$BUILD/source_hashes.txt" | tail -3)

printf '\nTSV: %s\n' "$TSV"
