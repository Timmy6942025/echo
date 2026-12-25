#ifndef BCJ_H
#define BCJ_H

#include <stddef.h>
#include <stdint.h>

/* Reversible branch-converter filters for executable code.  The filter
 * converts relative branch/call targets to absolute addresses before
 * coding; the decoder converts them back.  Same length in and out, so the
 * frame's plain length is unchanged.  Algorithms follow the xz BCJ
 * filters (0BSD), themselves derived from Igor Pavlov's LZMA SDK. */

#define BCJ_FILTER_NONE  0
#define BCJ_FILTER_X86   1
#define BCJ_FILTER_ARM   2
#define BCJ_FILTER_ARMT  3
#define BCJ_FILTER_ARM64 4
#define BCJ_FILTER_VAX   5
#define BCJ_FILTER_VAX2  6
#define BCJ_FILTER_SPARC 7
#define BCJ_FILTER_MAX   7
/* Highest filter id accepted by the 3-bit filter fields of the
 * cmfast/cmfast2/fppm flag bytes; filter 7 is wrapper-only. */
#define BCJ_FILTER_FLAG_MAX 6

/* Detect a PE/ELF or a.out VAX executable and pick the matching filter.
 * BCJ_FILTER_NONE means "not an executable": callers must leave the
 * input byte-identical in that case. */
int bcj_detect(const uint8_t *in, size_t n);

/* Detect a big-endian SPARC ELF executable.  Kept separate from
 * bcj_detect() so existing profiles and auto stay byte-identical; only
 * the opt-in SPARC BCJ token uses this filter. */
int bcj_detect_sparc(const uint8_t *in, size_t n);

/* In-place transform; n is unchanged.  bcj_decode is the exact inverse
 * of bcj_encode for the same filter.  Return 0 on success, -1 on a bad
 * filter id. */
int bcj_encode(int filter, uint8_t *buf, size_t n);
int bcj_decode(int filter, uint8_t *buf, size_t n);

const char *bcj_name(int filter);

#endif
