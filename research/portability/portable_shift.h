/* Proposed (NOT APPLIED) portable replacement for the implementation-defined
 * negative signed right shifts listed in RESULTS.md §4.1.
 *
 * C11 leaves `negative >> n` implementation-defined; GCC and Clang choose
 * arithmetic shift, but this header makes the rounding rule explicit and
 * valid on any two's-complement C11 implementation.  It is provided as a
 * research artefact under research/portability/ only; no core file was
 * changed.
 *
 * Semantics: floor(v / 2^n) (arithmetic shift), for 1 <= n <= 62.
 * The unsigned-magnitude form avoids negating INT64_MIN.
 */
#ifndef ECHO_PORTABLE_SHIFT_H
#define ECHO_PORTABLE_SHIFT_H

#include <stdint.h>
#include <assert.h>

static inline int64_t portable_ashr64(int64_t v, unsigned n)
{
    assert(n >= 1 && n <= 62);
    if (v >= 0)
        return v >> n;
    uint64_t mag = (uint64_t)(-(v + 1)) + UINT64_C(1); /* |v|, INT64_MIN-safe */
    int64_t q = (int64_t)(mag >> n);                  /* <= INT64_MAX for n>=1 */
    uint64_t rem = mag & ((UINT64_C(1) << n) - 1);
    return -q - (rem != 0);                           /* floor division */
}

static inline int32_t portable_ashr32(int32_t v, unsigned n)
{
    return (int32_t)portable_ashr64((int64_t)v, n);
}

/* Example replacements (illustrative, NOT applied):
 *   echo.c:105  p += (int32_t)portable_ashr64((int64_t)(target-p) * echo_rate_lut[n], 16);
 *   echo.c:146  v0 += (int)portable_ashr32((target-v0)*(128-w), ECHO_APM_SHIFT);
 *   echo.c:147  v1 += (int)portable_ashr32((target-v1)*w, ECHO_APM_SHIFT);
 *   echo.c:329  acc = portable_ashr64(acc, 16);
 *   echo.c:367  pv += (int32_t)portable_ashr64((int64_t)(target-pv) * echo_rate_lut[n], 16);
 *   echo.c:394  int64_t d = portable_ashr64((int64_t)err * bs->st[k], ECHO_MIX_SHIFT);
 *   echo.c:399  int64_t db = portable_ashr64((int64_t)err * 256, ECHO_MIX_SHIFT + 2);
 *
 * Verification suggested before adopting: build with -std=c11 -pedantic on
 * GCC/Clang and re-run research/portability/verify.sh; every SHA-256 in
 * logs/determinism.tsv must remain unchanged.
 */
#endif
