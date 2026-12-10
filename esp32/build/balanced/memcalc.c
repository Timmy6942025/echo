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
