#!/usr/bin/env bash
# Build host (Pi 4B) reference binaries for the Echo MCU profiles.
#
#   ./build.sh            # builds all profiles, esp32/echo_mcu = balanced
#   ./build.sh tiny       # builds only the named profile(s)
#
# The C sources are the EXISTING echo.c / proto.c / session.c / cli.c in the parent
# directory, referenced by symlink -- they are never modified. The only
# generated file is a guarded copy of echo.h, because upstream echo.h defines
# ECHO_MATCH_BITS and ECHO_HIST_MAX unconditionally (a plain -D is silently
# overridden). A firmware fork should add #ifndef guards to those two lines
# and delete this workaround.
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
SRC=$(cd "$HERE/../src" && pwd)
BUILD="$HERE/build"
mkdir -p "$BUILD"

CC=${CC:-gcc}
BASE_FLAGS=(-O3 -std=c11 -Wall -Wextra)

ALL_PROFILES=(tiny balanced max full)
if [ "$#" -gt 0 ]; then
    PROFILES=("$@")
else
    PROFILES=("${ALL_PROFILES[@]}")
fi

declare -A H HI MB CANDS VMAX APM HIST DROP OUT
H[tiny]=11;      HI[tiny]=8;  MB[tiny]=13;  CANDS[tiny]=2; VMAX[tiny]=32;  APM[tiny]=5; HIST[tiny]=20; DROP[tiny]=ECHO_DROP_LITE; OUT[tiny]=echo_tiny
H[balanced]=12;  HI[balanced]=9;  MB[balanced]=15; CANDS[balanced]=3; VMAX[balanced]=64; APM[balanced]=4; HIST[balanced]=20; DROP[balanced]=ECHO_DROP_FAST; OUT[balanced]=echo_mcu
H[max]=13;       HI[max]=10; MB[max]=16;   CANDS[max]=4; VMAX[max]=64;  APM[max]=2;  HIST[max]=20; DROP[max]=0u; OUT[max]=echo_max
H[full]=16;      HI[full]=11; MB[full]=19;  CANDS[full]=4; VMAX[full]=64; APM[full]=0;  HIST[full]=26; DROP[full]=0u; OUT[full]=echo_full

for p in "${PROFILES[@]}"; do
    if [ -z "${H[$p]+x}" ]; then
        echo "unknown profile '$p' (choose from ${ALL_PROFILES[*]})" >&2
        exit 2
    fi
done

# ---------------------------------------------------------------------------
# memcalc.c: every number is computed from the actual macros of this build.
# ---------------------------------------------------------------------------
write_memcalc() {
    cat > "$1/memcalc.c" <<'EOF'
#include "echo.h"
#include "tables.h"
#include <stdio.h>

#ifndef PROFILE_NAME
#define PROFILE_NAME "?"
#endif

int main(void) {
    const size_t esize = sizeof(EchoEntry);
    size_t entry_big   = (size_t)6 * ((size_t)1 << ECHO_HIBITS) * esize;
    size_t entry_small = (size_t)6 * ((size_t)1 << ECHO_HIBITS_HI) * esize;
    size_t match       = (size_t)5 * (size_t)ECHO_MATCH_SIZE * sizeof(uint32_t);
    /* flat_bits[] in echo.c is fixed: {3, 11, 11, 12, 12}. */
    size_t flat = ((size_t)(1u << 3) + (size_t)(1u << 11) +
                   (size_t)(1u << 11) + (size_t)(1u << 12) +
                   (size_t)(1u << 12)) * sizeof(EchoSlot);
    size_t apm1 = (size_t)(2048u >> ECHO_APM1_SHIFT) *
                  ECHO_APM_KNOTS * sizeof(uint16_t);
    size_t apm2 = (size_t)64 * ECHO_APM_KNOTS * sizeof(uint16_t);
    size_t ind  = (size_t)65536;
    size_t lut_ram   = sizeof(echo_stretch_lut) + sizeof(echo_squash_lut) +
                       sizeof(echo_rate_lut);
    size_t lut_flash = sizeof(echo_stretch_table) + sizeof(echo_squash_table) +
                       sizeof(echo_rate_table);
    size_t mixer = sizeof(((EchoPredictor *)0)->w);
    size_t fixed = entry_big + entry_small + match + flat + apm1 + apm2 + ind;
    size_t heap  = fixed + lut_ram + mixer;
    unsigned drop  = (unsigned)ECHO_DROP;
    unsigned ndrop = (unsigned)__builtin_popcount(drop);
    unsigned ndrop_entry = (unsigned)__builtin_popcount(drop & 0xFFFu);

    printf("=== profile %-8s : ECHO_HIBITS=%d ECHO_HIBITS_HI=%d "
           "ECHO_MATCH_BITS=%d ===\n",
           PROFILE_NAME, ECHO_HIBITS, ECHO_HIBITS_HI, ECHO_MATCH_BITS);
    printf("  compile flags: CANDS=%d VMAX=%d APM1_SHIFT=%d HIST_MAX=2^%d "
           "DROP=0x%08x (%d/17 models active, %d/12 entry models active)\n",
           ECHO_MATCH_CANDS, ECHO_MATCH_VMAX, ECHO_APM1_SHIFT,
           __builtin_ctz((unsigned)ECHO_HIST_MAX), drop, 17 - ndrop,
           12 - ndrop_entry);
    printf("  entry big    6 * 2^%-2d * %2zu B = %10zu B (%7.1f KiB)\n",
           ECHO_HIBITS, esize, entry_big, entry_big / 1024.0);
    printf("  entry small  6 * 2^%-2d * %2zu B = %10zu B (%7.1f KiB)\n",
           ECHO_HIBITS_HI, esize, entry_small, entry_small / 1024.0);
    printf("  match        5 * 2^%-2d *  4 B = %10zu B (%7.1f KiB)\n",
           ECHO_MATCH_BITS, match, match / 1024.0);
    printf("  flat         12296 * 8 B        = %10zu B (%7.1f KiB)\n",
           flat, flat / 1024.0);
    printf("  apm1         %4d * 33 * 2 B    = %10zu B (%7.1f KiB)\n",
           2048 >> ECHO_APM1_SHIFT, apm1, apm1 / 1024.0);
    printf("  apm2         64 * 33 * 2 B      = %10zu B (%7.1f KiB)\n",
           apm2, apm2 / 1024.0);
    printf("  ind_tab      65536 B            = %10zu B (%7.1f KiB)\n",
           ind, ind / 1024.0);
    printf("  LUT RAM      stretch+squash+rate= %10zu B (%7.1f KiB)\n",
           lut_ram, lut_ram / 1024.0);
    printf("  mixer        32*18*4 B          = %10zu B (%7.1f KiB)\n",
           mixer, mixer / 1024.0);
    printf("  ------------------------------------------------------------\n");
    printf("  fixed heap (tables only)        = %10zu B (%7.1f KiB, %5.2f MiB)\n",
           fixed, fixed / 1024.0, fixed / 1048576.0);
    printf("  + LUTs + mixer (per predictor)  = %10zu B (%7.1f KiB, %5.2f MiB)\n",
           heap, heap / 1024.0, heap / 1048576.0);
    printf("  + history cap (dynamic)         = %10zu B (%7.1f KiB, %5.2f MiB)\n",
           (size_t)ECHO_HIST_MAX, (size_t)ECHO_HIST_MAX / 1024.0,
           (size_t)ECHO_HIST_MAX / 1048576.0);
    printf("  sizeof(EchoPredictor) = %zu B; frozen LUTs in flash = %zu B\n\n",
           sizeof(EchoPredictor), lut_flash);
    return 0;
}
EOF
}

build_profile() {
    local p=$1 dir="$BUILD/$p"
    mkdir -p "$dir"

    # Guarded copy: -D ECHO_MATCH_BITS / ECHO_HIST_MAX now takes effect.
    awk '
      /^[[:space:]]*#[[:space:]]*define[[:space:]]+ECHO_MATCH_BITS([[:space:]]|$)/ && !m++ {
          print "#ifndef ECHO_MATCH_BITS"; print; print "#endif"; next
      }
      /^[[:space:]]*#[[:space:]]*define[[:space:]]+ECHO_HIST_MAX([[:space:]]|$)/ && !h++ {
          print "#ifndef ECHO_HIST_MAX"; print; print "#endif"; next
      }
      { print }
    ' "$SRC/echo.h" > "$dir/echo.h"

    # Compile the real sources via symlink, so quoted "echo.h" resolves to
    # the guarded copy in $dir (GCC searches the source's directory first).
    # proto.h is copied verbatim because its own #include "echo.h" resolves
    # relative to proto.h's directory, not to the .c file's directory.
    for f in echo.c proto.c session.c cli.c; do ln -sfn "$SRC/$f" "$dir/$f"; done
    cp -f "$SRC/proto.h" "$dir/proto.h"

    local flags=(
        "${BASE_FLAGS[@]}"
        -DECHO_HIBITS="${H[$p]}"
        -DECHO_HIBITS_HI="${HI[$p]}"
        -DECHO_MATCH_BITS="${MB[$p]}"
        -DECHO_MATCH_CANDS="${CANDS[$p]}"
        -DECHO_MATCH_VMAX="${VMAX[$p]}"
        -DECHO_APM1_SHIFT="${APM[$p]}"
        "-DECHO_HIST_MAX=(1u<<${HIST[$p]})"
        "-DECHO_DROP=${DROP[$p]}"
        "-DPROFILE_NAME=\"$p\""
        -I"$dir" -I"$SRC"
    )

    echo "Building profile '$p' with CC=$CC ${flags[*]}" >&2
    "$CC" "${flags[@]}" -o "$HERE/${OUT[$p]}" \
        "$dir/echo.c" "$dir/proto.c" "$dir/session.c" "$dir/cli.c" -lm

    write_memcalc "$dir"
    "$CC" "${flags[@]}" -o "$dir/memcalc" "$dir/memcalc.c" -lm
    "$dir/memcalc"
}

for p in "${PROFILES[@]}"; do
    build_profile "$p"
done

echo "Binaries:" >&2
for p in "${PROFILES[@]}"; do
    printf '  esp32/%-12s <- profile %s\n' "${OUT[$p]}" "$p" >&2
done
