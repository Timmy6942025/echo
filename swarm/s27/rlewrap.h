#ifndef RLEWRAP_H
#define RLEWRAP_H
#include <stddef.h>
#include <stdint.h>

/* Agent 27: RLE / zero-run prefilter wrapped around the FastLZ LZ coder.
 *
 * Wire format produced by rz_encode(), all big-endian:
 *   [u8 mode] [u8 profile] [u32 flz_len] [flz_len bytes: FastLZ frame]
 *   [u8 ESC]   -- present only for modes that use the inline RLE prefilter
 *
 * mode:
 *   0 RAW_LZ        frame = FastLZ(input),          profile must be 0
 *   1 RAW_LZS       frame = FastLZ(input),          profile must be 1
 *   2 RLE_LZ        frame = FastLZ(rle(input)),     ESC follows
 *   3 RLE_LZS       frame = FastLZ(rle(input)),     ESC follows
 *   4 D2_LZ         frame = FastLZ(d2(input))
 *   5 D2_LZS        frame = FastLZ(d2(input))
 *   6 D2RLE_LZ      frame = FastLZ(rle(d2(input))), ESC follows
 *   7 D2RLE_LZS     frame = FastLZ(rle(d2(input))), ESC follows
 *
 * d2  = period-2 byte differencing (held 16-bit values become zero runs)
 * rle = inline periodic run coding for periods 1,2,4,8
 *
 * The encoder scores the applicable candidates and keeps the smallest frame,
 * so size is never worse than plain FastLZ with the core `lz` profile
 * (apart from the 6-byte wrapper header). Cheap O(n) heuristics skip
 * irrelevant candidates, so text/telemetry costs a single LZ pass.
 */
size_t rz_compress_bound(size_t n);
size_t rz_encode(const uint8_t *in, size_t n, uint8_t *out, size_t cap);
int rz_decode(const uint8_t *enc, size_t enclen, uint8_t *out, size_t outlen);
const char *rz_error(void);
/* diagnostics from the most recent rz_encode() */
void rz_last(int *mode, int *profile, size_t *pn);

#endif
