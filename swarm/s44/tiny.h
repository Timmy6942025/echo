/* tiny.h -- dedicated tiny-packet fast path (<=256 B messages).
 *
 * Wire format, per message, all bytes counted:
 *   byte 0 : tag -- 0 = RAW, 1 = HUFF, 2 = EMPTY (RAW of a zero-length msg)
 *   byte 1 : n-1 (n = 1..256), ignored for tag 2
 *   payload: for RAW, the n bytes verbatim; for HUFF, canonical Huffman codes
 *            for the SHARED pre-trained codebook, MSB-first, zero-padded.
 *
 * The codebook is compiled into both endpoints (tinycode.h): ZERO model bytes
 * on the wire, and NO per-message model training.  A per-message RAW fallback
 * bounds expansion to 2 bytes for incompressible data.
 */
#ifndef TINY_H
#define TINY_H

#include <stddef.h>
#include <stdint.h>

#define TINY_MAXMSG  256u
#define TINY_MAXFRAME 512u   /* 2 + ceil(15*256/8) = 482 */

#ifdef __cplusplus
extern "C" {
#endif

void tiny_init(void);  /* build the decode lookup table; idempotent, ~32K fills */

/* Returns frame length (2..482), or 0 if n > 256. */
size_t tiny_encode(const unsigned char *msg, size_t n, unsigned char *out);

/* Returns 1 on success (sets *n), 0 on malformed/truncated frame. */
int tiny_decode(const unsigned char *frame, size_t flen,
                unsigned char *out, size_t *n);

#ifdef __cplusplus
}
#endif
#endif
