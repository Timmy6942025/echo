#ifndef ECHO_NUMERIC_H
#define ECHO_NUMERIC_H

#include "echo.h"

/* Byte-level delta coder for smooth 16-bit little-endian numeric telemetry.
 * Codes only the sign of a +/-1 step (plus a rare escape), so a random walk
 * costs about one bit per value. Both endpoints derive the delta statistics
 * from the decoded values; zero model bytes are transmitted. */
#define ECHO_PROFILE_NUMERIC 3u
#define ECHO_PROFILE_RAW     4u
#define ECHO_PROFILE_AUTO    5u
#define ECHO_PROFILE_BYTE    6u
#define ECHO_PROFILE_LZ      7u
#define ECHO_PROFILE_AUTOFAST 8u
#define ECHO_PROFILE_LZS      9u
#define ECHO_PROFILE_O5      10u
#define ECHO_PROFILE_LZSF    11u
#define ECHO_PROFILE_TEXT    12u
#define ECHO_PROFILE_DELTA   17u   /* 16-bit delta transform + MAX predictor */
#define ECHO_PROFILE_VARINT  18u   /* zigzag delta varints + MAX predictor */
#define ECHO_PROFILE_LOCAL   19u   /* block-reset order-0 coder for local bias */
#define ECHO_PROFILE_SMALL   20u   /* small-input tuned predictor (separate object; auto trial <=4 KiB) */
#define ECHO_PROFILE_ZFAST   21u   /* ZF1 sequence+rANS codec (standalone; dominates fastx) */
#define ECHO_PROFILE_BLOCK   22u   /* per-block codec switching container (opt-in) */
#define ECHO_PROFILE_ZFBLK   23u   /* block-parallel ZF4 container (opt-in) */
#define ECHO_PROFILE_ZF4     24u   /* ZF4 shared-bit-container tANS codec (opt-in) */
#define ECHO_PROFILE_STRIDE  26u   /* stride-transposed MAX predictor (auto trial) */
#define ECHO_PROFILE_BCJ     27u   /* executable filter container: [filter id][base profile][payload] */
#define ECHO_PROFILE_ZFCA    28u   /* cache-aware MAXDEC zfast, ca256 (separate object; opt-in) */
#define ECHO_PROFILE_ZF5     38u   /* LZ77 + static Huffman fast codec, 32 KiB window (separate object; opt-in) */
#define ECHO_PROFILE_ZF6     39u   /* LZ77 + token Huffman ultra-fast codec, 64 KiB window (separate object; opt-in) */
#define ECHO_PROFILE_CMFAST  40u   /* fast PPM + streak match/record contexts + BCJ (separate object; opt-in) */
#define ECHO_PROFILE_AURORA3 41u   /* Aurora3 LZ77 + context literal Huffman + rANS, >=50 MB/s decode (separate object; opt-in) */
#define ECHO_PROFILE_AURORA3_FAST 42u   /* Aurora3 fast-decode preset: Huffman commands, 9-bit literals, raw_sel<=2 */
#define ECHO_PROFILE_CMFAST2 43u   /* faster CMFAST PPM variant (separate object; opt-in) */
#define ECHO_PROFILE_AURORA3_SMALL 44u   /* Aurora3 small-file high-ratio fast-decode preset (opt-in) */
#define ECHO_PROFILE_AURORA3_SMALL46 46u /* Aurora3 small-file fast-decode preset with 100 B actual-size allowance (opt-in) */
#define ECHO_PROFILE_AURORA3_SMALL27 48u /* Aurora3 small-file preset: raw_sel 27 learned-cmap literals, fused nd1 decoder (opt-in) */
#define ECHO_PROFILE_AURORA4 45u   /* Aurora4: aurora3 variant 1 (deep bt parse, 64-table literals, min-match-3; opt-in) */
#define ECHO_PROFILE_AURORA5 47u   /* Aurora5: aurora3 variant 2 (16-bit literal contexts, prev-len/run contexts, 64 dist contexts; opt-in) */
#define ECHO_PROFILE_AURORA6 52u   /* Aurora6: LZ77 + static Huffman literals/sequences, DP parse, >=200 MB/s decode (separate object; opt-in) */
#define ECHO_PROFILE_AURORA6X 53u  /* Aurora6 extended: selectable pair code/bitmap (separate object; opt-in) */
#define ECHO_PROFILE_LZMA2 54u   /* LZMA-family LZ77 + static rANS context tables, DP parse (separate object; opt-in) */
#define ECHO_PROFILE_ZF7     51u   /* LZ77 + token Huffman ultra-fast codec, 64 KiB window, direct offsets (separate object; opt-in) */
#define ECHO_PROFILE_FPPM   49u   /* FPPM: fast PPM / LZ77+matched-literal codec (separate object; opt-in, codec 9) */
#define ECHO_PROFILE_ADLZ    13u   /* LZ + adaptive L1 literal coder */   /* text-tuned predictor (separate object) */
#define ECHO_PROFILE_NEURAL  34u   /* text CM + node x prev-nibble APM2 SSE (separate object) */

/* lanes = number of interleaved 16-bit value streams (1, 2 or 4).
 * echo_encode_numeric_auto tries each and returns the best encoding plus
 * the chosen lane count. */
uint8_t *echo_encode_numeric(const uint8_t *in, size_t inlen, size_t *outlen,
                             unsigned lanes);
uint8_t *echo_decode_numeric(const uint8_t *in, size_t inlen, size_t *outlen,
                             size_t expected_len, unsigned lanes);
size_t echo_numeric_size(const uint8_t *in, size_t inlen, unsigned lanes);
uint8_t *echo_encode_numeric_auto(const uint8_t *in, size_t inlen,
                                  size_t *outlen, unsigned *lanes_out);
/* Early-abort variants: if the coded length exceeds `limit` bytes the
 * trial is abandoned and NULL is returned (the caller already holds a
 * candidate of length <= limit, so an aborted trial can never win).
 * limit == 0 means unlimited.  Completed results are byte-identical to
 * the corresponding unlimited calls. */
uint8_t *echo_encode_numeric_limit(const uint8_t *in, size_t inlen,
                                   size_t *outlen, unsigned lanes,
                                   size_t limit);
uint8_t *echo_encode_numeric_auto_limit(const uint8_t *in, size_t inlen,
                                        size_t *outlen, unsigned *lanes_out,
                                        size_t limit);
#endif
