#!/bin/bash
# UBSan / ASan / valgrind checks. Runs under research/portability only.
set -u
ROOT=/home/timmy/echo
D=$ROOT/research/portability
cd "$ROOT" || exit 1
mkdir -p "$D/corpora_small" "$D/logs"

for c in english.txt source.txt num_walk_pm1.bin random.bin; do
    head -c 16384 "$c" > "$D/corpora_small/$c"
done

SRC="src/echo.c src/cli.c src/proto.c src/session.c src/numeric.c"
gcc -O1 -g -fsanitize=undefined -fno-omit-frame-pointer -std=c11 $SRC -lm -o "$D/bin/echo-ubsan" 2>"$D/logs/ubsan-build.log"
echo "ubsan build rc=$?"
gcc -O1 -g -fsanitize=address -fno-omit-frame-pointer -std=c11 $SRC -lm -o "$D/bin/echo-asan" 2>"$D/logs/asan-build.log"
echo "asan build rc=$?"

export UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=0
: > "$D/logs/ubsan.log"
for c in english.txt source.txt num_walk_pm1.bin random.bin; do
    for p in max fast lite numeric raw auto; do
        "$D/bin/echo-ubsan" enc "$D/corpora_small/$c" "$D/logs/u.$c.$p.echo" "$p" >>"$D/logs/ubsan.log" 2>&1
        echo "ubsan enc rc=$? $c $p" >>"$D/logs/ubsan.log"
        "$D/bin/echo-ubsan" dec "$D/logs/u.$c.$p.echo" "$D/logs/u.$c.$p.out" >>"$D/logs/ubsan.log" 2>&1
        echo "ubsan dec rc=$? $c $p" >>"$D/logs/ubsan.log"
    done
done
echo "UBSAN runtime errors: $(grep -c 'runtime error:' "$D/logs/ubsan.log" || true)" | tee "$D/logs/ubsan-summary.txt"
grep 'runtime error:' "$D/logs/ubsan.log" | sort | uniq -c | head -40 >>"$D/logs/ubsan-summary.txt"

export ASAN_OPTIONS=detect_leaks=1:halt_on_error=0
: > "$D/logs/asan.log"
for c in english.txt num_walk_pm1.bin; do
    for p in max numeric auto; do
        "$D/bin/echo-asan" enc "$D/corpora_small/$c" "$D/logs/a.$c.$p.echo" "$p" >>"$D/logs/asan.log" 2>&1
        echo "asan enc rc=$? $c $p" >>"$D/logs/asan.log"
        "$D/bin/echo-asan" dec "$D/logs/a.$c.$p.echo" "$D/logs/a.$c.$p.out" >>"$D/logs/asan.log" 2>&1
        echo "asan dec rc=$? $c $p" >>"$D/logs/asan.log"
    done
done
echo "ASAN errors: $(grep -cE 'ERROR: AddressSanitizer' "$D/logs/asan.log" || true)" | tee "$D/logs/asan-summary.txt"
grep -E 'ERROR: AddressSanitizer|SUMMARY: AddressSanitizer' "$D/logs/asan.log" | sort | uniq -c | head -20 >>"$D/logs/asan-summary.txt"

: > "$D/logs/valgrind.log"
for c in english.txt num_walk_pm1.bin; do
    for p in max numeric auto; do
        valgrind --error-exitcode=99 --leak-check=full --track-origins=yes \
            "$D/bin/echo-gcc-O2" enc "$D/corpora_small/$c" "$D/logs/v.$c.$p.echo" "$p" \
            >>"$D/logs/valgrind.log" 2>&1
        echo "valgrind enc rc=$? $c $p" >>"$D/logs/valgrind.log"
        valgrind --error-exitcode=99 --leak-check=full --track-origins=yes \
            "$D/bin/echo-gcc-O2" dec "$D/logs/v.$c.$p.echo" "$D/logs/v.$c.$p.out" \
            >>"$D/logs/valgrind.log" 2>&1
        echo "valgrind dec rc=$? $c $p" >>"$D/logs/valgrind.log"
    done
done
grep -E 'definitely lost|indirectly lost|Invalid read|Invalid write|uninitialised|ERROR SUMMARY|valgrind (enc|dec) rc=' "$D/logs/valgrind.log" > "$D/logs/valgrind-summary.txt"
echo "SANITIZERS DONE" | tee -a "$D/logs/sanitize-progress.log"
