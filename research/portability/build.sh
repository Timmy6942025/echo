#!/bin/bash
# Build Echo with multiple compilers / optimisation profiles.
# All outputs stay under research/portability/. Core files are untouched.
set -u
ROOT=/home/timmy/echo
D=$ROOT/research/portability
SRC="src/echo.c src/cli.c src/proto.c src/session.c src/numeric.c"
mkdir -p "$D/bin" "$D/logs"
cd "$ROOT" || exit 1

log=$D/logs/build.log
: > "$log"

build() {
    name=$1; shift
    cc=$1; shift
    echo "BUILD $name: $cc $* -std=c11 -Wall -Wextra $SRC -lm -o bin/echo-$name" | tee -a "$log"
    "$cc" "$@" -std=c11 -Wall -Wextra $SRC -lm -o "$D/bin/echo-$name" 2>>"$log"
    rc=$?
    echo "  rc=$rc" | tee -a "$log"
    if [ $rc -eq 0 ]; then
        sha256sum "$D/bin/echo-$name" | tee -a "$log"
    fi
}

build gcc-O0   gcc -O0
build gcc-O2   gcc -O2
build gcc-O3   gcc -O3
build gcc-O3-native gcc -O3 -march=native
build gcc-Os   gcc -Os
build clang-O2 clang-18 -O2
build clang-O3-native clang-18 -O3 -march=native
build gcc-O2-fastmath gcc -O2 -ffast-math

echo "=== compiler versions ===" | tee -a "$log"
gcc --version | head -1 | tee -a "$log"
clang-18 --version | head -1 | tee -a "$log"

echo "=== ILP32 probe (expected unsupported on aarch64) ===" | tee -a "$log"
echo 'int main(void){return 0;}' > "$D/logs/probe.c"
for flag in -mabi=ilp32 -m32 -mx32; do
    echo "gcc $flag logs/probe.c -o logs/probe" | tee -a "$log"
    gcc $flag "$D/logs/probe.c" -o "$D/logs/probe" >>"$log" 2>&1
    echo "  rc=$?" | tee -a "$log"
done

echo "=== dynamic libm dependency of codec ===" | tee -a "$log"
for b in "$D"/bin/echo-*; do
    printf '%s: ' "$(basename "$b")" | tee -a "$log"
    (readelf -Ws "$b" | grep -E ' log2@| log2$' || echo 'no log2 symbol') | tee -a "$log"
done
