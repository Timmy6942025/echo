#!/bin/bash
# Build baseline and optimized binaries from isolated copies of core sources.
set -e
cd "$(dirname "$0")"
CC=${CC:-gcc}
CFLAGS="-O3 -march=native -funroll-loops -flto -std=c11 -Wall -Wextra"
SRC_C="echo.c cli.c proto.c session.c numeric.c fastlz.c plz.c"
build() {
    local dir=$1 out=$2
    mkdir -p "obj_$(basename "$dir")"
    local objs=""
    for f in $SRC_C; do
        $CC $CFLAGS -c -o "obj_$(basename "$dir")/${f%.c}.o" "$dir/$f"
        objs="$objs obj_$(basename "$dir")/${f%.c}.o"
    done
    $CC $CFLAGS "-DORDER=3" "-DHASHBITS=12" "-DSEED=2" "-DMAXTOT=8192" \
        "-DRECIP=1" "-DSCANV=1" "-DLAST=1" "-DCFG_ID=44" \
        -c -o "obj_$(basename "$dir")/fb.o" "$dir/fb.c"
    $CC $CFLAGS -o "$out" $objs "obj_$(basename "$dir")/fb.o" -lm
}
build src_base echo_base
build src_opt echo_opt
echo "built echo_base and echo_opt"
