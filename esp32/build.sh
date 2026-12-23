#!/usr/bin/env bash
# Build host (Pi 4B) reference binaries for the Echo MCU profiles.
#
#   ./build.sh            # builds all profiles, esp32/echo_mcu = balanced
#   ./build.sh tiny       # builds only the named profile(s)
#
# The C sources are the EXISTING sources in ../src, referenced by symlink --
# they are never modified. The only generated file is a guarded copy of
# echo.h, because upstream echo.h defines ECHO_HIST_MAX unconditionally (a
# plain -D is silently overridden). A firmware fork should add #ifndef
# guards to that line and delete this workaround.
#
# The CLI links the full codec portfolio (numeric, fb, fastlz, turbo, zfast,
# zfca, zf5, elza/elza_fast/elza64, prism, aurora2, bcj, ppm_lite, ...), so
# those objects are compiled once from ../src with the same per-object flags
# as the top-level Makefile and linked into every profile binary. Only
# echo.c and cli.c carry the MCU profile macros (echo.c uses the table-size
# and drop macros; cli.c uses ECHO_DROP in the Helix v5 warm-up path), so
# those two are compiled per profile.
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
H[max]=13;       HI[max]=10; MB[max]=16;   CANDS[max]=3; VMAX[max]=64;  APM[max]=2;  HIST[max]=20; DROP[max]=0u; OUT[max]=echo_max
H[full]=16;      HI[full]=11; MB[full]=19;  CANDS[full]=3; VMAX[full]=64; APM[full]=0;  HIST[full]=26; DROP[full]=0u; OUT[full]=echo_full

for p in "${PROFILES[@]}"; do
    if [ -z "${H[$p]+x}" ]; then
        echo "unknown profile '$p' (choose from ${ALL_PROFILES[*]})" >&2
        exit 2
    fi
done

# ---------------------------------------------------------------------------
# Shared codec objects: same per-object flags as the top-level Makefile.
# ---------------------------------------------------------------------------
COMMON="$BUILD/common"
mkdir -p "$COMMON"

ZFCA_CONF=(-DZF_ROW=1 -DZF_ROWSTEPS=256 -DZF_LAZY_FULL=1 -DZF_LAZY_DEPTH=3
           -DZF_HB4=18 -DZF_HB8=16 -DZF_INSLIMIT=6 -DZF_PROBEGATE=1000000
           -DZF_ROWBREAK=4096 -DZF_TAB8SKIP=1000000 -DZF_NOTAIL8=0
           -DZF_ROWWIN=262144 -DZF_ROWASSOC=16 -DZF_ROWPF_SRC=3)
ZF5_CONF=(-DZF_ROW=1 -DZF_ROWSTEPS=256 -DZF_LAZY_FULL=1 -DZF_LAZY_DEPTH=3
          -DZF_HB4=18 -DZF_HB8=16 -DZF_INSLIMIT=6 -DZF_PROBEGATE=1000000
          -DZF_ROWBREAK=4096 -DZF_TAB8SKIP=1000000 -DZF_NOTAIL8=0
          -DZF_ROWWIN=32768 -DZF_ROWASSOC=16 -DZF_ROWPF_SRC=3)
ZF6_CONF=(-DZF_ROW=1 -DZF_ROWSTEPS=256 -DZF_LAZY_FULL=1 -DZF_LAZY_DEPTH=3
          -DZF_HB4=18 -DZF_HB8=16 -DZF_INSLIMIT=6 -DZF_PROBEGATE=1000000
          -DZF_ROWBREAK=4096 -DZF_TAB8SKIP=1000000 -DZF_NOTAIL8=0
          -DZF_ROWWIN=65535 -DZF_ROWASSOC=16 -DZF_ROWPF_SRC=3)

src_newer() {
    [ -n "$(find "$SRC" -maxdepth 1 -type f \( -name '*.c' -o -name '*.h' \) \
              -newer "$1" -print -quit)" ]
}

build_common() {
    local name=$1 src=$2; shift 2
    local obj="$COMMON/$name.o"
    if [ -f "$obj" ] && ! src_newer "$obj"; then
        return
    fi
    echo "Building common object $name" >&2
    "$CC" "${BASE_FLAGS[@]}" -I"$SRC" "$@" -c -o "$obj" "$SRC/$src"
}

build_common proto proto.c
build_common session session.c
build_common numeric numeric.c
build_common fb fb.c -DORDER=3 -DHASHBITS=12 -DSEED=2 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=44
build_common fb5 fb.c -DORDER=5 -DCTXCLASS=1 -DHASHBITS=14 -DSEED=2 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=85 -Dfb_encode=fb_encode_o5 -Dfb_decode=fb_decode_o5 -Dfb_config_name=fb5_config_name
build_common fblocal fb.c -DORDER=0 -DBLOCK=96 -DMAXTOT=640 -DINITCOUNT=1 -DCFG_ID=91 -Dfb_encode=fb_encode_local -Dfb_decode=fb_decode_local -Dfb_config_name=fb_config_name_local
build_common fastlz fastlz.c
build_common fastlzh fastlz.c -DFLZ_ADLIT -DFLZ_compress=AD_compress -DFLZ_decompress=AD_decompress -DFLZ_compressBound=AD_compressBound -DFLZ_defaults=AD_defaults -DFLZ_error=AD_error -DFLZ_stats=AD_stats
build_common adlit adlit.c
build_common plz plz.c
build_common pecho pecho.c
build_common turbo turbo.c
build_common pturbo pturbo.c
build_common ranku ranku.c
build_common zfast zfast.c
build_common zfca zfast.c -include "$SRC/zfca_rename.h" "${ZFCA_CONF[@]}"
build_common bcj bcj.c
build_common ppm_lite ppm_lite.c
build_common elza elza.c
build_common elza_fast elza.c -DELZA_DEPTH=128 -DELZA_NICE=64 -DELZA_DP_ITERS=1 -Delza_dp_iters=elzaf_dp_iters -Delza_compress_bound=elzaf_compress_bound -Delza_encode=elzaf_encode -Delza_decode=elzaf_decode -Delza_encode_dict=elzaf_encode_dict -Delza_decode_dict=elzaf_decode_dict
build_common elza64 elza64.c -Delza_dp_iters=elza64_dp_iters -Delza_compress_bound=elza64_compress_bound -Delza_encode=elza64_encode -Delza_decode=elza64_decode
build_common prism prism.c
build_common aurora2 aurora2.c
build_common zf5 zf5.c -include "$SRC/zf5_rename.h" "${ZF5_CONF[@]}"
build_common zf6 zf6.c -include "$SRC/zf6_rename.h" "${ZF6_CONF[@]}"
build_common echotxt echo.c -include "$SRC/txt_rename.h" -DTXT_BUILD -DECHO_MIXCTX=512 -DECHO_MIX_LAYOUT=9 -DECHO_MIX_SHIFT=11 -DECHO_COUNT_LIMIT=1023 -DECHO_MATCH_MARGIN=3 -DECHO_MATCH_VMAX=32 -DECHO_APM_BLEND1=3 -DECHO_ET_IDX_TOP=1 -DECHO_HIBITS_HI=7 -DECHO_APM1_CTX=15 -DECHO_APM1_ROWS=4096 -DECHO_APM2_CTX=28 -DECHO_APM2_ROWS=1024 -DECHO_APM2_RATE=10 -DECHO_ECOUNT_LIMIT=29 -DECHO_DROP=2048
build_common echonn echo.c -include "$SRC/nn_rename.h" -DTXT_BUILD -DECHO_MIXCTX=512 -DECHO_MIX_LAYOUT=9 -DECHO_MIX_SHIFT=11 -DECHO_COUNT_LIMIT=1023 -DECHO_MATCH_MARGIN=3 -DECHO_MATCH_VMAX=32 -DECHO_APM_BLEND1=2 -DECHO_ET_IDX_TOP=1 -DECHO_HIBITS_HI=7 -DECHO_APM1_CTX=15 -DECHO_APM1_ROWS=4096 -DECHO_APM2_CTX=64 -DECHO_APM2_ROWS=4096 -DECHO_APM2_RATE=10 -DECHO_APM_BLEND2=2 -DECHO_ECOUNT_LIMIT=29 -DECHO_DROP=2048
build_common echosmall echo.c -include "$SRC/sm_rename.h" -DSMALL_BUILD -DECHO_MIXCTX=512 -DECHO_MIX_LAYOUT=12 -DECHO_MIX_SHIFT=9 -DECHO_COUNT_LIMIT=255 -DECHO_MATCH_MARGIN=3 -DECHO_MATCH_VMAX=16 -DECHO_APM_BLEND1=3 -DECHO_ET_IDX_TOP=1 -DECHO_HIBITS=17 -DECHO_HIBITS_HI=7 -DECHO_APM1_CTX=15 -DECHO_APM1_ROWS=4096 -DECHO_APM2_CTX=28 -DECHO_APM2_ROWS=1024 -DECHO_APM2_RATE=9 -DECHO_ECOUNT_LIMIT=15 -DECHO_DROP=8192 -DECHO_MIX_PRIOR=196608 -DECHO_MIX_BIAS=8192 -DECHO_MATCH_CANDS=1 -DECHO_RUN_BITS=5 -DECHO_SMALL_FLAT=1

COMMON_OBJS=()
for o in proto session numeric fb fb5 fblocal fastlz fastlzh adlit plz pecho \
         turbo pturbo ranku zfast zfca bcj ppm_lite elza elza_fast elza64 \
         prism aurora2 zf5 zf6 echotxt echonn echosmall; do
    COMMON_OBJS+=("$COMMON/$o.o")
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
    size_t apm1 = (size_t)ECHO_APM1_ROWS * ECHO_APM_KNOTS * sizeof(uint16_t);
    size_t apm2 = (size_t)ECHO_APM2_ROWS * ECHO_APM_KNOTS * sizeof(uint16_t);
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
    printf("  compile flags: CANDS=%d VMAX=%d APM1_SHIFT=%d APM1_CTX=%d "
           "HIST_MAX=2^%d DROP=0x%08x (%d/17 models active, "
           "%d/12 entry models active)\n",
           ECHO_MATCH_CANDS, ECHO_MATCH_VMAX, ECHO_APM1_SHIFT, ECHO_APM1_CTX,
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
           ECHO_APM1_ROWS, apm1, apm1 / 1024.0);
    printf("  apm2         %4d * 33 * 2 B    = %10zu B (%7.1f KiB)\n",
           ECHO_APM2_ROWS, apm2, apm2 / 1024.0);
    printf("  ind_tab      65536 B            = %10zu B (%7.1f KiB)\n",
           ind, ind / 1024.0);
    printf("  LUT RAM      stretch+squash+rate= %10zu B (%7.1f KiB)\n",
           lut_ram, lut_ram / 1024.0);
    printf("  mixer        %d*%d*4 B          = %10zu B (%7.1f KiB)\n",
           ECHO_MIXCTX, ECHO_NMODELS + 1, mixer, mixer / 1024.0);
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
    # (ECHO_MATCH_BITS is already #ifndef-guarded in current echo.h; the
    # extra guard is harmless. ECHO_HIST_MAX is still unconditional.)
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
    for f in echo.c cli.c; do ln -sfn "$SRC/$f" "$dir/$f"; done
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
    # echo.h defaults ECHO_APM1_CTX=2, whose context index is fixed at 2048
    # rows and ignores ECHO_APM1_SHIFT.  Pairing a non-default shift with
    # layout 2 overflows the ECHO_APM1_ROWS = 4096 >> shift table.  Layout 0
    # uses ECHO_APM1_SHIFT and fits those rows exactly, so the reduced
    # profiles use it; `full` keeps the upstream default layout.
    if [ "${APM[$p]}" -gt 0 ]; then
        flags+=(-DECHO_APM1_CTX=0)
    fi

    local stamp="$dir/flags.stamp"
    local cur="CC=$CC ${flags[*]}"
    local rebuild=0
    if [ ! -f "$dir/echo.o" ] || [ ! -f "$dir/cli.o" ] || \
       [ ! -f "$HERE/${OUT[$p]}" ] || [ ! -f "$stamp" ] || \
       [ "$(cat "$stamp")" != "$cur" ] || src_newer "$dir/echo.o"; then
        rebuild=1
    fi

    echo "Building profile '$p' with CC=$CC ${flags[*]}" >&2
    if [ "$rebuild" = 1 ]; then
        "$CC" "${flags[@]}" -c -o "$dir/echo.o" "$dir/echo.c"
        "$CC" "${flags[@]}" -c -o "$dir/cli.o" "$dir/cli.c"
        printf '%s\n' "$cur" > "$stamp"
    fi
    write_memcalc "$dir"
    "$CC" "${flags[@]}" -o "$HERE/${OUT[$p]}" \
        "$dir/echo.o" "$dir/cli.o" "${COMMON_OBJS[@]}" -lpthread -lm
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
